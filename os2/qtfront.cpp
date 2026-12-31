/*
 * qtfront.cpp: Qt 6 Widgets front end for Simon Tatham's Portable Puzzle
 * Collection, written for the OS/2 / ArcaOS port. One program holds every
 * puzzle; each keeps its own saved game and preferences.
 * Licence: MIT, like the collection (see LICENCE).
 */
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFontMetrics>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>
#include <cstdarg>

#include "os2keys.h"
#include "gameinfo.h"

extern "C" {
#include "puzzles.h"
}
#undef min
#undef max

class Board;

struct frontend {
    Board *board;
};

struct blitter {
    QPixmap pixmap;
    int w, h, x, y;
};

static QString dataDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir;
}

/* The drawing area: the puzzle paints into a pixmap which is shown centred. */
class Board : public QWidget
{
public:
    midend *me = nullptr;
    frontend fe;
    QPixmap canvas;
    QPainter painter;
    QVector<QColor> colours;
    QTimer timer;
    QElapsedTimer clock;
    QLabel *status = nullptr;
    int index = -1;
    int pressed = 0;

    explicit Board(QWidget *parent) : QWidget(parent)
    {
        fe.board = this;
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(200, 200);
        connect(&timer, &QTimer::timeout, this, [this] {
            const float seconds = clock.restart() / 1000.0f;
            if (me)
                midend_timer(me, seconds);
        });
    }

    ~Board() override { close_game(); }

    QColor colour(int i) const
    {
        return i >= 0 && i < colours.size() ? colours.at(i) : QColor(Qt::black);
    }

    void open_game(int which);
    void close_game();
    void save_game();
    void save_prefs();
    void fit();

    QPoint origin() const
    {
        return QPoint((width() - canvas.width()) / 2, (height() - canvas.height()) / 2);
    }

    void key(int button, int x = 0, int y = 0)
    {
        if (me)
            midend_process_key(me, x, y, button);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), colours.isEmpty() ? palette().window().color() : colour(0));
        if (!canvas.isNull())
            p.drawPixmap(origin(), canvas);
    }

    void resizeEvent(QResizeEvent *) override { fit(); }

    static int button_of(const QMouseEvent *event)
    {
        if (event->button() == Qt::MiddleButton || (event->modifiers() & Qt::ControlModifier))
            return MIDDLE_BUTTON;
        if (event->button() == Qt::RightButton || (event->modifiers() & Qt::ShiftModifier))
            return RIGHT_BUTTON;
        return LEFT_BUTTON;
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        setFocus();
        pressed = button_of(event);
        const QPoint p = event->position().toPoint() - origin();
        key(pressed, p.x(), p.y());
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override { mousePressEvent(event); }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!pressed)
            return;
        const QPoint p = event->position().toPoint() - origin();
        key(pressed - LEFT_BUTTON + LEFT_DRAG, p.x(), p.y());
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!pressed)
            return;
        const QPoint p = event->position().toPoint() - origin();
        const int release = pressed - LEFT_BUTTON + LEFT_RELEASE;
        pressed = 0;
        key(release, p.x(), p.y());
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        const Qt::KeyboardModifiers mods = event->modifiers();
        int button = 0;
        switch (event->key()) {
        case Qt::Key_Up: button = CURSOR_UP; break;
        case Qt::Key_Down: button = CURSOR_DOWN; break;
        case Qt::Key_Left: button = CURSOR_LEFT; break;
        case Qt::Key_Right: button = CURSOR_RIGHT; break;
        case Qt::Key_Return:
        case Qt::Key_Enter: button = CURSOR_SELECT; break;
        case Qt::Key_Space: button = CURSOR_SELECT2; break;
        case Qt::Key_Backspace:
        case Qt::Key_Delete: button = '\b'; break;
        default: break;
        }
        if (button) {
            if (mods & Qt::ControlModifier)
                button |= MOD_CTRL;
            if (mods & Qt::ShiftModifier)
                button |= MOD_SHFT;
        } else {
            if (event->text().size() != 1 || event->text().at(0).unicode() >= 127) {
                QWidget::keyPressEvent(event);
                return;
            }
            button = event->text().at(0).unicode();
            if (mods & Qt::KeypadModifier)
                button |= MOD_NUM_KEYPAD;
        }
        key(button);
    }
};

/* ---- the drawing API ------------------------------------------------ */

static Board *board_of(drawing *dr)
{
    return GET_HANDLE_AS_TYPE(dr, frontend)->board;
}

static void qt_draw_text(drawing *dr, int x, int y, int fonttype, int fontsize,
                         int align, int colour, const char *text)
{
    Board *b = board_of(dr);
    QFont font(fonttype == FONT_FIXED ? "Courier" : QApplication::font().family());
    if (fonttype == FONT_FIXED)
        font.setStyleHint(QFont::Monospace);
    font.setPixelSize(fontsize > 0 ? fontsize : 1);
    font.setBold(true);
    const QFontMetrics fm(font);
    const QString s = QString::fromUtf8(text);
    const int w = fm.horizontalAdvance(s);
    if (align & ALIGN_HCENTRE)
        x -= w / 2;
    else if (align & ALIGN_HRIGHT)
        x -= w;
    if (align & ALIGN_VCENTRE)
        y += (fm.ascent() - fm.descent()) / 2;
    b->painter.setFont(font);
    b->painter.setPen(b->colour(colour));
    b->painter.drawText(x, y, s);
}

static void qt_draw_rect(drawing *dr, int x, int y, int w, int h, int colour)
{
    Board *b = board_of(dr);
    b->painter.setRenderHint(QPainter::Antialiasing, false);
    b->painter.fillRect(x, y, w, h, b->colour(colour));
}

static void qt_draw_line(drawing *dr, int x1, int y1, int x2, int y2, int colour)
{
    Board *b = board_of(dr);
    b->painter.setRenderHint(QPainter::Antialiasing, x1 != x2 && y1 != y2);
    b->painter.setPen(QPen(b->colour(colour), 1));
    b->painter.drawLine(x1, y1, x2, y2);
}

static void qt_draw_thick_line(drawing *dr, float thickness, float x1, float y1,
                               float x2, float y2, int colour)
{
    Board *b = board_of(dr);
    b->painter.setRenderHint(QPainter::Antialiasing, true);
    b->painter.setPen(QPen(b->colour(colour), thickness, Qt::SolidLine, Qt::FlatCap));
    b->painter.drawLine(QPointF(x1, y1), QPointF(x2, y2));
}

static void shape_style(Board *b, int fill, int outline)
{
    b->painter.setRenderHint(QPainter::Antialiasing, true);
    b->painter.setPen(QPen(b->colour(outline), 1));
    b->painter.setBrush(fill < 0 ? QBrush(Qt::NoBrush) : QBrush(b->colour(fill)));
}

static void qt_draw_polygon(drawing *dr, const int *coords, int npoints,
                            int fillcolour, int outlinecolour)
{
    Board *b = board_of(dr);
    QPolygonF polygon;
    for (int i = 0; i < npoints; ++i)
        polygon << QPointF(coords[2 * i] + 0.5, coords[2 * i + 1] + 0.5);
    shape_style(b, fillcolour, outlinecolour);
    b->painter.drawPolygon(polygon);
    b->painter.setBrush(Qt::NoBrush);
}

static void qt_draw_circle(drawing *dr, int cx, int cy, int radius,
                           int fillcolour, int outlinecolour)
{
    Board *b = board_of(dr);
    shape_style(b, fillcolour, outlinecolour);
    b->painter.drawEllipse(QPointF(cx + 0.5, cy + 0.5), radius, radius);
    b->painter.setBrush(Qt::NoBrush);
}

static void qt_draw_update(drawing *dr, int x, int y, int w, int h)
{
    Board *b = board_of(dr);
    b->update(QRect(b->origin() + QPoint(x, y), QSize(w, h)));
}

static void qt_clip(drawing *dr, int x, int y, int w, int h)
{
    board_of(dr)->painter.setClipRect(x, y, w, h);
}

static void qt_unclip(drawing *dr)
{
    board_of(dr)->painter.setClipping(false);
}

static void qt_start_draw(drawing *dr)
{
    Board *b = board_of(dr);
    if (!b->painter.isActive() && !b->canvas.isNull())
        b->painter.begin(&b->canvas);
}

static void qt_end_draw(drawing *dr)
{
    Board *b = board_of(dr);
    if (b->painter.isActive())
        b->painter.end();
}

static void qt_status_bar(drawing *dr, const char *text)
{
    Board *b = board_of(dr);
    if (b->status)
        b->status->setText(QString::fromUtf8(text));
}

static blitter *qt_blitter_new(drawing *, int w, int h)
{
    blitter *bl = new blitter;
    bl->w = w;
    bl->h = h;
    bl->x = bl->y = 0;
    return bl;
}

static void qt_blitter_free(drawing *, blitter *bl)
{
    delete bl;
}

static void qt_blitter_save(drawing *dr, blitter *bl, int x, int y)
{
    Board *b = board_of(dr);
    const bool active = b->painter.isActive();
    if (active)
        b->painter.end();
    bl->x = x;
    bl->y = y;
    bl->pixmap = b->canvas.copy(x, y, bl->w, bl->h);
    if (active)
        b->painter.begin(&b->canvas);
}

static void qt_blitter_load(drawing *dr, blitter *bl, int x, int y)
{
    Board *b = board_of(dr);
    if (bl->pixmap.isNull())
        return;
    /* copy() pads what lies outside the canvas, which drawing clips away again */
    b->painter.drawPixmap(x, y, bl->pixmap);
}

static const struct drawing_api qt_drawing = {
    1,
    qt_draw_text,
    qt_draw_rect,
    qt_draw_line,
    qt_draw_polygon,
    qt_draw_circle,
    qt_draw_update,
    qt_clip,
    qt_unclip,
    qt_start_draw,
    qt_end_draw,
    qt_status_bar,
    qt_blitter_new,
    qt_blitter_free,
    qt_blitter_save,
    qt_blitter_load,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, /* printing */
    nullptr, nullptr,                                     /* line width, dotted */
    nullptr,                                              /* text fallback */
    qt_draw_thick_line,
};

/* ---- what the puzzles ask of the platform --------------------------- */

extern "C" {

void fatal(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const QString message = QString::vasprintf(fmt, ap);
    va_end(ap);
    QMessageBox::critical(nullptr, "Puzzles", message);
    exit(1);
}

void frontend_default_colour(frontend *, float *output)
{
    output[0] = output[1] = output[2] = 0.9f;
}

void activate_timer(frontend *fe)
{
    if (fe && fe->board && !fe->board->timer.isActive()) {
        fe->board->clock.start();
        fe->board->timer.start(20);
    }
}

void deactivate_timer(frontend *fe)
{
    if (fe && fe->board)
        fe->board->timer.stop();
}

void get_random_seed(void **randseed, int *randseedsize)
{
    qint64 *seed = snew(qint64);
    *seed = QDateTime::currentMSecsSinceEpoch();
    *randseed = seed;
    *randseedsize = sizeof(*seed);
}

}

/* ---- saved games and preferences ------------------------------------ */

static void write_bytes(void *ctx, const void *buf, int len)
{
    static_cast<QByteArray *>(ctx)->append(static_cast<const char *>(buf), len);
}

struct Reader {
    QByteArray data;
    int pos;
};

static bool read_bytes(void *ctx, void *buf, int len)
{
    Reader *r = static_cast<Reader *>(ctx);
    if (len < 0 || r->pos + len > r->data.size())
        return false;
    memcpy(buf, r->data.constData() + r->pos, len);
    r->pos += len;
    return true;
}

static QByteArray read_file(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

static void write_file(const QString &path, const QByteArray &data)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(data);
}

void Board::open_game(int which)
{
    close_game();
    index = which;
    const QString base = dataDir() + '/' + gameInfo[which].id;
    me = midend_new(&fe, gamelist[which], &qt_drawing, &fe);
    Reader prefs = { read_file(base + ".prefs"), 0 };
    if (!prefs.data.isEmpty())
        midend_load_prefs(me, read_bytes, &prefs);
    Reader saved = { read_file(base + ".sav"), 0 };
    bool restored = false;
    if (!saved.data.isEmpty())
        restored = midend_deserialise(me, read_bytes, &saved) == nullptr;
    if (!restored)
        midend_new_game(me);
    int n = 0;
    float *values = midend_colours(me, &n);
    colours.clear();
    for (int i = 0; i < n; ++i)
        colours << QColor::fromRgbF(values[3 * i], values[3 * i + 1], values[3 * i + 2]);
    sfree(values);
    if (status)
        status->clear();
    fit();
}

void Board::save_game()
{
    if (!me)
        return;
    QByteArray data;
    midend_serialise(me, write_bytes, &data);
    write_file(dataDir() + '/' + gameInfo[index].id + ".sav", data);
}

void Board::save_prefs()
{
    if (!me)
        return;
    QByteArray data;
    midend_save_prefs(me, write_bytes, &data);
    write_file(dataDir() + '/' + gameInfo[index].id + ".prefs", data);
}

void Board::close_game()
{
    if (!me)
        return;
    save_game();
    timer.stop();
    midend_free(me);
    me = nullptr;
}

/* Choose the largest tile size which fits, and draw everything again. */
void Board::fit()
{
    if (!me || width() < 1 || height() < 1)
        return;
    int w = width(), h = height();
    midend_size(me, &w, &h, true, 1.0);
    if (painter.isActive())
        painter.end();
    canvas = QPixmap(w, h);
    canvas.fill(colour(0));
    midend_force_redraw(me);
    update();
}

/* ---- the window ------------------------------------------------------ */

class Window : public QMainWindow
{
public:
    Window()
    {
        auto *split = new QSplitter(this);
        list = new QListWidget(split);
        for (int i = 0; i < gamecount; ++i) {
            auto *item = new QListWidgetItem(gameInfo[i].name, list);
            item->setToolTip(QString("%1\n%2").arg(gameInfo[i].kind, gameInfo[i].objective));
        }
        auto *right = new QWidget(split);
        auto *column = new QVBoxLayout(right);
        column->setContentsMargins(0, 0, 0, 0);
        goal = new QLabel(right);
        goal->setWordWrap(true);
        goal->setContentsMargins(8, 4, 8, 4);
        board = new Board(right);
        column->addWidget(goal);
        column->addWidget(board, 1);
        split->setStretchFactor(1, 1);
        split->setSizes({160, 640});
        setCentralWidget(split);

        board->status = new QLabel(this);
        statusBar()->addWidget(board->status, 1);

        buildMenus();
        connect(list, &QListWidget::currentRowChanged, this, [this](int row) { choose(row); });

        QSettings settings;
        if (!restoreGeometry(settings.value("geometry").toByteArray()))
            resize(820, 620);
        const QString last = settings.value("game").toString();
        int row = 0;
        for (int i = 0; i < gamecount; ++i)
            if (last == gameInfo[i].id)
                row = i;
        list->setCurrentRow(row);
        board->setFocus();
    }

protected:
    void closeEvent(QCloseEvent *event) override
    {
        board->save_game();
        QSettings settings;
        settings.setValue("geometry", saveGeometry());
        if (board->index >= 0)
            settings.setValue("game", gameInfo[board->index].id);
        event->accept();
    }

private:
    QListWidget *list;
    Board *board;
    QLabel *goal;
    QMenu *typeMenu;
    QAction *solveAction;

    void choose(int row)
    {
        if (row < 0)
            return;
        board->open_game(row);
        setWindowTitle(QString("%1 - Puzzles").arg(gameInfo[row].name));
        goal->setText(gameInfo[row].objective);
        solveAction->setEnabled(gamelist[row]->can_solve);
        rebuildTypes();
        board->setFocus();
    }

    void newGame()
    {
        if (!board->me)
            return;
        midend_new_game(board->me);
        board->fit();
    }

    void buildMenus()
    {
        QMenu *game = menuBar()->addMenu("&Game");
        auto add = [this](QMenu *menu, const QString &text, const QKeySequence &keys, auto slot) {
            QAction *action = menu->addAction(text);
            action->setShortcut(keys);
            connect(action, &QAction::triggered, this, slot);
            return action;
        };
        add(game, "&New", QKeySequence("F2"), [this] { newGame(); });
        add(game, "&Restart", QKeySequence("F3"), [this] {
            if (board->me)
                midend_restart_game(board->me);
        });
        game->addSeparator();
        add(game, "&Undo", QKeySequence("Ctrl+Z"), [this] { board->key(UI_UNDO); });
        add(game, "Re&do", QKeySequence("Ctrl+Y"), [this] { board->key(UI_REDO); });
        solveAction = add(game, "&Solve", QKeySequence("F5"), [this] {
            if (!board->me)
                return;
            const char *error = midend_solve(board->me);
            if (error)
                QMessageBox::information(this, "Solve", error);
        });
        game->addSeparator();
        add(game, "Game &ID...", QKeySequence(), [this] { configure(CFG_DESC); });
        add(game, "Random s&eed...", QKeySequence(), [this] { configure(CFG_SEED); });
        add(game, "&Preferences...", QKeySequence(), [this] { configure(CFG_PREFS); });
        game->addSeparator();
        add(game, "&Quit", QKeySequence("Ctrl+X"), [this] { close(); });

        typeMenu = menuBar()->addMenu("&Type");

        QMenu *help = menuBar()->addMenu("&Help");
        add(help, "&How to play", QKeySequence("F1"), [this] {
            if (board->index < 0)
                return;
            QMessageBox::information(this, gameInfo[board->index].name,
                    QString("%1\n\nMouse: left, right and middle buttons make the moves.\n"
                            "Keyboard: arrows move, Enter and Space select, digits where numbers go.\n\n"
                            "F2 new game, F3 restart, Ctrl+Z undo, Ctrl+Y redo, F5 solve.\n\n"
                            "Full manual: https://www.chiark.greenend.org.uk/~sgtatham/puzzles/doc/")
                            .arg(gameInfo[board->index].objective));
        });
        add(help, "&About", QKeySequence(), [this] {
            QMessageBox::about(this, "Puzzles",
                    "Simon Tatham's Portable Puzzle Collection\n"
                    "https://www.chiark.greenend.org.uk/~sgtatham/puzzles/\n\n"
                    "Copyright (c) 2004-2024 Simon Tatham and contributors. MIT licence.\n"
                    "Qt 6 front end for OS/2 and ArcaOS by OS2World.");
        });
    }

    void addPresets(QMenu *menu, struct preset_menu *presets)
    {
        for (int i = 0; i < presets->n_entries; ++i) {
            const struct preset_menu_entry &entry = presets->entries[i];
            if (entry.submenu) {
                addPresets(menu->addMenu(QString::fromUtf8(entry.title)), entry.submenu);
                continue;
            }
            QAction *action = menu->addAction(QString::fromUtf8(entry.title));
            action->setCheckable(true);
            action->setData(entry.id);
            game_params *params = entry.params;
            connect(action, &QAction::triggered, this, [this, params] {
                midend_set_params(board->me, params);
                newGame();
                markType();
            });
        }
    }

    void markType()
    {
        const int current = midend_which_preset(board->me);
        const auto actions = typeMenu->findChildren<QAction *>();
        for (QAction *action : actions)
            if (action->isCheckable())
                action->setChecked(action->data().toInt() == current);
    }

    void rebuildTypes()
    {
        typeMenu->clear();
        const auto submenus = typeMenu->findChildren<QMenu *>(Qt::FindDirectChildrenOnly);
        qDeleteAll(submenus);
        int limit = 0;
        addPresets(typeMenu, midend_get_presets(board->me, &limit));
        if (gamelist[board->index]->can_configure) {
            typeMenu->addSeparator();
            QAction *custom = typeMenu->addAction("&Custom...");
            connect(custom, &QAction::triggered, this, [this] { configure(CFG_SETTINGS); });
        }
        markType();
    }

    /* The puzzles describe their own settings; show them as a dialog. */
    void configure(int which)
    {
        if (!board->me)
            return;
        char *title = nullptr;
        config_item *cfg = midend_get_config(board->me, which, &title);
        QDialog dialog(this);
        dialog.setWindowTitle(QString::fromUtf8(title));
        sfree(title);
        auto *form = new QFormLayout(&dialog);
        QVector<QWidget *> editors;
        for (config_item *item = cfg; item->type != C_END; ++item) {
            const QString name = QString::fromUtf8(item->name);
            QWidget *editor = nullptr;
            if (item->type == C_STRING) {
                auto *line = new QLineEdit(QString::fromUtf8(item->u.string.sval), &dialog);
                line->setMinimumWidth(260);
                form->addRow(name, line);
                editor = line;
            } else if (item->type == C_CHOICES) {
                auto *combo = new QComboBox(&dialog);
                const QString all = QString::fromUtf8(item->u.choices.choicenames);
                combo->addItems(all.mid(1).split(all.left(1)));
                combo->setCurrentIndex(item->u.choices.selected);
                form->addRow(name, combo);
                editor = combo;
            } else {
                auto *box = new QCheckBox(name, &dialog);
                box->setChecked(item->u.boolean.bval);
                form->addRow(box);
                editor = box;
            }
            editors << editor;
        }
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() == QDialog::Accepted) {
            for (int i = 0; i < editors.size(); ++i) {
                config_item &item = cfg[i];
                if (item.type == C_STRING) {
                    sfree(item.u.string.sval);
                    item.u.string.sval = dupstr(static_cast<QLineEdit *>(editors[i])->text().toUtf8().constData());
                } else if (item.type == C_CHOICES) {
                    item.u.choices.selected = static_cast<QComboBox *>(editors[i])->currentIndex();
                } else {
                    item.u.boolean.bval = static_cast<QCheckBox *>(editors[i])->isChecked();
                }
            }
            const char *error = midend_set_config(board->me, which, cfg);
            if (error) {
                QMessageBox::warning(this, "Puzzles", error);
            } else if (which == CFG_PREFS) {
                board->save_prefs();
                board->fit();
            } else {
                newGame();
                markType();
            }
        }
        free_cfg(cfg);
        board->setFocus();
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("puzzles");
    app.setOrganizationName("tatham");
    app.setApplicationDisplayName("Puzzles");
    new Os2Keys(&app);
    Window window;
    window.show();
    return app.exec();
}
