#pragma once
#include <QtWidgets>
namespace Style {
constexpr int W = 900, H = 554, side = 250, left = 278, right = 870, first = 162, step = 34;
constexpr int opening = 510, closing = 250, transition = 330, decode = 310, hover = 120, focus = 150,
              toggle = 150, slide = 200;
const QColor ink("#f2f2f2"), dim("#888888"), quiet("#606060"), rule(255, 255, 255, 31),
    fill(255, 255, 255, 18), black(10, 10, 10, 184), rail(5, 5, 5, 144);
inline bool pixelTimes = false;
inline void loadFonts() {
  for (auto path : {":/fonts/TerminusTTF.ttf", ":/fonts/LiberationSerif-Regular.ttf"})
    if (QFontDatabase::addApplicationFont(path) < 0)
      qWarning() << "Cannot load" << path;
  pixelTimes = QFontDatabase::families().contains("Pixelated Times New Roman");
}
QFont font(int size, bool book = false) {
  QFont f(book ? (pixelTimes ? "Pixelated Times New Roman" : "Liberation Serif") : "Terminus (TTF)");
  f.setPixelSize(book && pixelTimes ? qRound(size * 1.78) : size);
  if (book && !pixelTimes)
    f.setStyleStrategy(QFont::NoAntialias);
  f.setHintingPreference(QFont::PreferFullHinting);
  return f;
}
double unit(double x) { return std::clamp(x, 0., 1.); }
double ease(double t) {
  static auto curve = []() {
    QEasingCurve c(QEasingCurve::BezierSpline);
    c.addCubicBezierSegment({.22, 1}, {.36, 1}, {1, 1});
    return c;
  }();
  return curve.valueForProgress(unit(t));
}
struct Motion {
  double from = 0, to = 0;
  int at = -1000, ms = focus;
  double value(int t) const { return from + (to - from) * ease(double(t - at) / ms); }
  void go(double v, int t, int d = focus) {
    if (to == v)
      return;
    from = value(t);
    to = v;
    at = t;
    ms = d;
  }
};
} // namespace Style
struct Panel : QWidget {
  struct Model {
    QLabel *status, *detail, *notice;
    QListWidget *nav, *list;
    QComboBox *iface;
    QCheckBox *tcp, *udp;
    QLineEdit *search;
    QPlainTextEdit *journal;
    QPushButton *start, *stop, *restart, *install, *choose, *reset, *save, *apply, *select, *refresh;
  } m;
  struct Row {
    QString title, hint;
    QAbstractButton *button = nullptr;
  };
  std::function<void()> pickFolder, openUpdates;
  QVector<Row> rows;
  QElapsedTimer clock;
  QTimer frames;
  QPixmap noise{128, 128}, old;
  Style::Motion bar, hot[4], switches[6], focus[10];
  int page = 0, index = 0, offset = 0, change = -1000, end = 0, exitAt = -1, over = -1;
  QString message;
  QStringList logLines;
  bool confirm() {
    QMessageBox dialog(QMessageBox::NoIcon, "Zapret Control",
                       "Сохранить выбранные настройки перед запуском?",
                       QMessageBox::Yes | QMessageBox::Cancel, this);
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setFont(Style::font(16));
    dialog.button(QMessageBox::Yes)->setText("Сохранить");
    dialog.button(QMessageBox::Cancel)->setText("Отмена");
    dialog.setDefaultButton(QMessageBox::Cancel);
    dialog.setStyleSheet(
        "QMessageBox{background:#101010;border:1px solid #999} "
        "QLabel,QPushButton{color:#eee;background:transparent;padding:10px} QPushButton{border:1px "
        "solid #555} QPushButton:hover,QPushButton:focus{background:#333}");
    return dialog.exec() == QMessageBox::Yes;
  }
  void wrapLog() {
    logLines.clear();
    QFontMetrics fm(Style::font(14));
    for (auto line : m.journal->toPlainText().split('\n')) {
      line.remove(QRegularExpression("^.{7}(?=\\d\\d:)"));
      line.replace(QRegularExpression("^(\\d\\d:\\d\\d:\\d\\d) [^ ]+ "), "\\1  ");
      while (!line.isEmpty()) {
        int len = std::min(80, int(line.size()));
        while (len > 1 && fm.horizontalAdvance(line.left(len)) > 575)
          --len;
        if (len < line.size()) {
          int word = line.lastIndexOf(' ', len);
          if (word > 35)
            len = word + 1;
        }
        logLines << line.left(len);
        line.remove(0, len);
      }
    }
    offset = std::max(0, int(logLines.size()) - 15);
    update();
  }
  int msgUntil = 0;
  bool ready = false;
  QStringList titles = {"Сервис", "Стратегии", "Журнал", "Запуск"};
  QStringList descriptions = {"Состояние службы, подключение и игровые фильтры",
                              "Выбор стратегии из установленных файлов",
                              "События службы за текущую загрузку", "Автозапуск и поведение окна"};
  QCheckBox *options[4];
  std::function<bool()> keepTray;
  void restore() {
    exitAt = -1;
    if (!isVisible()) {
      clock.restart();
      end = 0;
      change = -1000;
      old = {};
      msgUntil = 0;
      bar.at = -1000;
      for (auto &v : switches)
        v.at = -1000;
      for (auto &v : focus)
        v.at = -1000;
      for (auto &v : hot)
        v.at = -1000;
      show();
      animate(550);
    }
    raise();
    activateWindow();
  }
  Panel(Model model) : m(model) {
    setWindowTitle("Zapret Control");
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    setFixedSize(Style::W, Style::H);
    noise.fill(Qt::transparent);
    QPainter n(&noise);
    QRandomGenerator rng(42);
    for (int i = 0; i < 5000; i++) {
      n.setPen(QColor(255, 255, 255, rng.bounded(6)));
      n.drawPoint(rng.bounded(128), rng.bounded(128));
    }
    for (int i = 0; i < 2; ++i) {
      auto b = i ? m.udp : m.tcp;
      switches[i].to = b->isChecked();
      connect(b, &QCheckBox::toggled, this, [this, i](bool v) {
        switches[i].go(v, now(), Style::toggle);
        animate(160);
      });
    }
    for (int i = 0; i < 4; i++) {
      options[i] = new QCheckBox(this);
      options[i]->hide();
      connect(options[i], &QCheckBox::toggled, this, [this, i](bool on) {
        switches[2 + i].go(on, now(), Style::toggle);
        animate(160);
      });
    }
    frames.setTimerType(Qt::PreciseTimer);
    frames.setInterval(16);
    connect(&frames, &QTimer::timeout, this, [this] {
      if (exitAt >= 0 && now() - exitAt >= Style::closing) {
        frames.stop();
        hide();
        if (!keepTray || !keepTray())
          QCoreApplication::exit(0);
        return;
      }
      update();
      if (now() > end)
        frames.stop();
    });
    connect(m.nav, &QListWidget::currentRowChanged, this, [this](int p) { switchPage(p); });
    connect(m.journal, &QPlainTextEdit::textChanged, this, [this] { wrapLog(); });
    connect(m.search, &QLineEdit::textChanged, this, [this] {
      offset = 0;
      update();
    });
    clock.start();
    sync();
    setIndex(0);
    animate(550);
  }
  int now() const { return clock.isValid() ? int(clock.elapsed()) : 0; }
  void animate(int ms) {
    end = std::max(end, now() + ms);
    if (!frames.isActive())
      frames.start();
    update();
  }
  void sync() {
    bool install = !m.install->isHidden();
    rows = {{"Стратегия", "Открой список или меняй стратегию стрелками.", m.choose},
            {"Интерфейс", "Выбери сетевой интерфейс стрелками ← →."},
            {"GameFilter TCP", "Игровая фильтрация для TCP.", m.tcp},
            {"GameFilter UDP", "Игровая фильтрация для UDP.", m.udp},
            {"Сбросить выбор", "Загрузить настройки с диска.", m.reset},
            {"Сохранить", "Записать конфигурацию без перезапуска.", m.save},
            {"Применить", "Сохранить настройки и перезапустить службу.", m.apply}};
    if (install)
      rows.prepend({"Установить службу", "Установить службу и включить автозапуск.", m.install});
    else {
      rows.prepend({"Перезапустить", "Перезапустить с выбранными настройками.", m.restart});
      bool active = m.stop->isEnabled() || m.status->text().contains("работает");
      rows.prepend({active ? "Остановить" : "Запустить", m.detail->text(), active ? m.stop : m.start});
    }
    if (page == 3)
      rows = {{"Автозапуск Zapret", "Запускать системную службу при загрузке компьютера.", options[0]},
              {"Автозапуск интерфейса", "Открывать панель при входе в графическую сессию.", options[1]},
              {"Запуск свёрнутым", "При входе скрывать окно в трей. Из меню окно открывается сразу.",
               options[2]},
              {"Сворачивать в трей при закрытии",
               "Esc и крестик скроют окно. Для выхода используй меню трея.", options[3]}};
    index = std::min(index, int(rows.size() - 1));
    if (message != m.notice->text()) {
      message = m.notice->text();
      msgUntil = ready ? now() + 5500 : 0;
      QTimer::singleShot(5600, this, [this] { update(); });
    }
    ready = true;
    update();
  }
  void switchPage(int p) {
    if (p == page || !isVisible())
      return;
    msgUntil = 0;
    over = -1;
    if (p == 1) {
      auto items = m.list->findItems(m.choose->text().section("   >", 0, 0), Qt::MatchExactly);
      if (!items.isEmpty() && !items[0]->isHidden())
        m.list->setCurrentItem(items[0]);
    }
    old = grab(QRect(252, 94, 642, 442));
    page = p;
    sync();
    change = now();
    bar.go(p, change, Style::slide);
    offset = p == 1 ? std::clamp(int(visibleRows().indexOf(m.list->currentRow())) - 6, 0,
                                 std::max(0, int(visibleRows().size()) - 12))
                    : 0;
    index = 0;
    for (auto &h : focus)
      h = {};
    setIndex(0);
    animate(Style::transition + 20);
  }
  QVector<int> visibleRows() const {
    QVector<int> a;
    for (int i = 0; i < m.list->count(); i++)
      if (!m.list->item(i)->isHidden())
        a << i;
    return a;
  }
  void moveList(int d) {
    auto a = visibleRows();
    if (a.isEmpty())
      return;
    int i = std::clamp(int(a.indexOf(m.list->currentRow())) + d, 0, int(a.size() - 1));
    m.list->setCurrentRow(a[i]);
    offset = std::clamp(offset, i - 11, i);
    update();
  }
  void setIndex(int i) {
    if (index != i)
      msgUntil = 0;
    index = (i + rows.size()) % rows.size();
    for (int k = 0; k < rows.size(); k++)
      focus[k].go(index == k, now());
    animate(160);
  }
  int y(int i) const {
    if (page == 3)
      return 130 + 38 * i + (i >= 2 ? 48 : 0);
    int split = rows.size() - 7;
    return 126 + i * 32 + (i >= split ? 32 : 0) + (i >= split + 4 ? 34 : 0);
  }
  void activate(int dir = 0) {
    if (page == 3) {
      options[index]->click();
      sync();
      return;
    }
    if (!page && !m.iface->isEnabled())
      return;
    if (page == 2) {
      m.refresh->click();
      return;
    }
    if (page == 1) {
      m.select->click();
      return;
    }
    auto b = rows[index].button;
    if (!b) {
      int count = m.iface->count();
      if (count)
        m.iface->setCurrentIndex((m.iface->currentIndex() + count + (dir ? dir : 1)) % count);
    } else if (dir && b == m.choose) {
      QString prev = m.choose->text().section("   >", 0, 0);
      m.search->clear();
      auto found = m.list->findItems(prev, Qt::MatchExactly);
      if (!found.isEmpty())
        m.list->setCurrentItem(found.first());
      int count = m.list->count();
      if (count) {
        m.list->setCurrentRow((m.list->currentRow() + count + dir) % count);
        m.select->click();
      }
    } else if (!dir || b == m.tcp || b == m.udp)
      b->click();
    sync();
  }

  void closeEvent(QCloseEvent *e) override {
    e->ignore();
    if (exitAt < 0) {
      exitAt = now();
      animate(275);
    }
  }
  void keyPressEvent(QKeyEvent *e) override {
    int k = e->key();
    if (k == Qt::Key_F3) {
      openUpdates();
      return;
    }
    if (k == Qt::Key_F2) {
      pickFolder();
      return;
    }
    if (k == Qt::Key_Escape) {
      close();
      return;
    }
    if (k == Qt::Key_Tab || k == Qt::Key_Backtab) {
      m.nav->setCurrentRow((page + (k == Qt::Key_Tab ? 1 : 3)) % 4);
      return;
    }
    if (k >= 49 && k <= 52 && (page != 1 || m.search->text().isEmpty())) {
      m.nav->setCurrentRow(k - 49);
      return;
    }
    if (k == Qt::Key_Up || k == Qt::Key_Down) {
      int d = k == Qt::Key_Up ? -1 : 1;
      if (!page || page == 3)
        setIndex(index + d);
      else
        scroll(d);
      return;
    }
    if (k == Qt::Key_Return || k == Qt::Key_Enter) {
      activate();
      return;
    }
    if (page == 1) {
      QApplication::sendEvent(m.search, e);
      update();
      return;
    }
    if (k == Qt::Key_Space)
      activate();
    if ((!page || page == 3) && (k == Qt::Key_Left || k == Qt::Key_Right))
      activate(k == Qt::Key_Left ? -1 : 1);
    if (page == 2 && e->matches(QKeySequence::Copy))
      QApplication::clipboard()->setText(m.journal->toPlainText());
  }
  bool event(QEvent *e) override {
    if (e->type() == QEvent::KeyPress) {
      keyPressEvent(static_cast<QKeyEvent *>(e));
      return true;
    }
    return QWidget::event(e);
  }
  void scroll(int d) {
    if (page == 1)
      moveList(d);
    else if (page == 2) {
      offset = std::clamp(offset + d, 0, std::max(0, int(logLines.size()) - 15));
      update();
    }
  }
  void wheelEvent(QWheelEvent *e) override { scroll(e->angleDelta().y() > 0 ? -3 : 3); }
  int hit(QPoint pt) const {
    int x = pt.x(), v = pt.y();
    if (x < 245 && v >= 350 && v < 385)
      return 82;
    if (x < 245 && v >= 385 && v < 432)
      return 81;
    if (x > 849 && v < 46)
      return 80;
    if (x < 250 && v >= 142 && v < 302)
      return 10 + (v - 142) / 40;
    if (x < 270 || x > 885)
      return -1;
    if (page == 1 && v >= 148 && v < 460)
      return 20 + (v - 148) / 26;
    if (page == 1 && v >= 104 && v < 145)
      return 70;
    if (page == 2 && v >= 100 && v < 134)
      return 60;
    if (!page || page == 3)
      for (int i = 0; i < rows.size(); i++)
        if (v >= y(i) && v < y(i) + 31)
          return i;
    return -1;
  }
  void leaveEvent(QEvent *) override {
    over = -1;
    for (auto &h : hot)
      h.go(0, now(), Style::hover);
    animate(140);
  }
  void mouseMoveEvent(QMouseEvent *e) override {
    int h = hit(e->pos());
    if (h == over)
      return;
    over = h;
    setCursor(h < 0 ? Qt::ArrowCursor : Qt::PointingHandCursor);
    for (int i = 0; i < 4; i++)
      hot[i].go(h == 10 + i, now(), Style::hover);
    if (h >= 0 && h < 10)
      setIndex(h);
    if (h >= 20 && h < 32) {
      auto a = visibleRows();
      int j = offset + h - 20;
      if (j < a.size())
        m.list->setCurrentRow(a[j]);
    }
    animate(155);
  }
  void mousePressEvent(QMouseEvent *e) override {
    if (e->button() != Qt::LeftButton)
      return;
    int h = hit(e->pos());
    if (h == 82) {
      openUpdates();
      return;
    }
    if (h == 81) {
      pickFolder();
      return;
    }
    if (h == 80)
      close();
    else if (h >= 10 && h < 14)
      m.nav->setCurrentRow(h - 10);
    else if (h >= 0 && h < 10) {
      setIndex(h);
      auto b = rows[h].button;
      int x = e->pos().x();
      activate((!b || b == m.choose) && x >= 568 ? (x < 604 ? -1 : x > 831 ? 1 : 0) : 0);
    } else if (h >= 20 && h < 32) {
      auto a = visibleRows();
      int j = offset + h - 20;
      if (j < a.size()) {
        m.list->setCurrentRow(a[j]);
        activate();
      }
    } else if (h == 60)
      activate();
    else if (h == 70) {
      if (e->pos().x() > 820)
        m.search->clear();
      else
        m.search->selectAll();
      update();
    } else if (e->pos().y() < 95)
      windowHandle()->startSystemMove();
  }
  void paintEvent(QPaintEvent *) override {
    using namespace Style;
    int t = now(), dt = t - change;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    double reveal =
        exitAt < 0 ? ease(t / double(opening - 50)) : 1 - ease((t - exitAt) / double(closing));
    QPainterPath shape;
    shape.addRoundedRect(QRectF(.5, .5, W - 1, 1 + (H - 2) * reveal), 10, 10);
    p.setClipPath(shape);
    p.fillRect(rect(), black);
    p.fillRect(0, 0, side, H, rail);
    p.drawTiledPixmap(rect(), noise);
    auto txt = [&](int x, int y, int w, int h, QString s, QColor c, int fs = 14, bool serif = false,
                   int align = Qt::AlignLeft) {
      p.setFont(Style::font(fs, serif));
      p.setPen(c);
      p.drawText(QRect(x, y, w, h), align | Qt::AlignVCenter | Qt::TextSingleLine,
                 p.fontMetrics().elidedText(s, Qt::ElideRight, w));
    };
    auto line = [&](int x, int y, int x2, int y2) { p.fillRect(x, y, x2 - x + 1, y2 - y + 1, rule); };
    auto title = [&](int x, QString s, int elapsed) {
      QString chars = "#%&@!?/\\*+=$<>_";
      int count = unit(elapsed / double(decode)) * s.size();
      p.save();
      const int scale = Style::pixelTimes ? 1 : 2;
      p.translate(x, 51);
      p.scale(scale, scale);
      p.setFont(Style::font(36 / scale, true));
      QFontMetrics fm(p.font());
      p.setPen(ink);
      for (int i = 0; i < s.size(); i++) {
        auto c = i < count ? s[i] : chars[(i * 7 + elapsed / 38 * 11) % chars.size()];
        p.drawText(fm.horizontalAdvance(s.left(i)), 0, QString(c));
      }
      p.restore();
    };
    line(side, 18, side, H - 19);
    title(27, "Zapret", std::max(0, t - 65));
    title(left, titles[page], std::max(0, std::min(t - 72, dt)));
    txt(28, 57, 195, 18, "control", dim, 12);
    txt(left, 57, 565, 20, descriptions[page], dim);
    txt(852, 14, 38, 28, "×", over == 80 ? ink : dim, 20, false, Qt::AlignCenter);
    p.setOpacity(unit((t - 110) / 145.));
    int ybar = 144 + qRound(40 * bar.value(t));
    p.fillRect(17, ybar, 224, 36, fill);
    p.fillRect(17, ybar, 2, 36, ink);
    for (int i = 0; i < 4; i++) {
      p.setOpacity(unit((t - 120 - i * 28) / 145.));
      int v = 142 + i * 40;
      double a = std::max(hot[i].value(t), 1 - std::abs(i - bar.value(t)));
      int g = 132 + 108 * a;
      txt(27 + int(6 * a), v, 175, 40, titles[i], QColor(g, g, g), 19, true);
      txt(202, v, 32, 40, QString::number(i + 1), i == page ? ink : quiet, 13, false, Qt::AlignRight);
    }
    p.setOpacity(unit((t - 320) / 150.));
    txt(28, 352, 215, 32, "F3     Обновления    ›", over == 82 ? ink : dim, 14);
    txt(28, 391, 215, 32, "F2     Папка zapret  ›", over == 81 ? ink : dim, 14);
    QStringList tips = {"tab / 1–4   раздел",      "↑↓          выбор",       "←→          значение",
                        "space       переключить", "enter       подтвердить", "esc         закрыть"};
    for (int i = 0; i < tips.size(); i++)
      txt(28, 440 + i * 15, 212, 16, tips[i], dim, 12);
    p.setOpacity(1);
    if (dt < 100 && !old.isNull()) {
      p.setOpacity(1 - unit(dt / 100.));
      p.drawPixmap(252, 94, old);
      p.setOpacity(1);
    }
    auto fade = [&](int i) {
      p.setOpacity(unit((t - 170 - i * 18) / 125.) * unit((dt - 65 - i * 17) / 110.));
    };
    auto group = [&](int v, QString s) {
      txt(286, v, 245, 24, s, ink, 18, true);
      line(295 + QFontMetrics(Style::font(18, true)).horizontalAdvance(s), v + 13, v == 99 ? 625 : 860,
           v + 13);
    };
    QString hint;

    if (page == 0 || page == 3) {
      fade(0);
      group(99, page == 3 ? "Автозапуск" : "Служба");
      txt(540, 98, 321, 25, m.status->text(), ink, 14, false, Qt::AlignRight);
      int split = page == 3 ? -10 : rows.size() - 7;
      for (int i = 0; i < rows.size(); i++) {
        fade(i);
        int v = y(i);
        auto r = rows[i];
        auto b = r.button;
        if (page == 3 && i == 2)
          group(v - 32, "Системный трей");
        if (i == split)
          group(v - 29, "Подключение");
        if (i == split + 4)
          group(v - 30, "Конфигурация");
        bool enabled = !b ? m.iface->isEnabled() : b->isEnabled();
        double a = focus[i].value(t);
        p.fillRect(278, v, 592, 31, QColor(255, 255, 255, int(18 * a)));
        if (a > .1)
          txt(284, v, 16, 31, "›", ink, 18);
        QColor color = !enabled ? quiet : index == i ? ink : QColor(192, 192, 192);
        txt(301, v, page == 3 ? 495 : 250, 31, r.title, color, 16);
        if (page == 3 || b == m.udp || b == m.tcp) {
          double z = switches[page == 3 ? i + 2 : int(b == m.udp)].value(t);
          int x = 818;
          p.setPen(color);
          p.drawRect(x + .0, v + 7, 40, 18);
          for (int j = 0; j < int(z * 11); j++)
            for (int k = 0; k < 6; k++)
              p.fillRect(x + 3 + j * 2, v + 10 + k * 2, 1, 1, dim);
          p.fillRect(x + 3 + int(z * 22), v + 10, 12, 12, z > .5 ? ink : dim);
        } else if (!b || b == m.choose) {
          txt(565, v, 36, 31, "‹", color, 18, false, Qt::AlignCenter);
          txt(604, v, 226, 31, b ? b->text().section("   >", 0, 0) : m.iface->currentText(), color, 15,
              false, Qt::AlignCenter);
          txt(833, v, 35, 31, "›", color, 18, false, Qt::AlignCenter);
        } else
          txt(560, v, 299, 31, index == i ? "[ enter ]" : "↵", enabled ? dim : quiet, 14, false,
              Qt::AlignRight);
      }
      hint = rows[index].hint;
    } else if (page == 1) {
      auto a = visibleRows();
      fade(0);
      txt(288, 104, 500, 35, "/  " + m.search->text() + "_", ink, 16);
      txt(775, 104, 85, 35, QString::number(a.size()) + "   ×", dim, 14, false, Qt::AlignRight);
      line(280, 142, 868, 142);
      if (a.isEmpty())
        txt(292, 166, 520, 30, "Нет совпадений", dim);
      for (int i = 0; i < 12 && i + offset < a.size(); i++) {
        fade(i);
        int v = 148 + i * 26;
        auto item = m.list->item(a[i + offset]);
        bool on = item == m.list->currentItem();
        if (on)
          p.fillRect(278, v, 588, 26, fill);
        txt(284, v, 552, 26, (on ? "› " : "  ") + item->text(), on ? ink : QColor(183, 183, 183), 16);
        if (m.choose->text() == item->text() + "   >")
          txt(795, v, 68, 26, "выбрана", dim, 14);
      }
      if (a.size() > 12) {
        line(880, 149, 880, 458);
        p.fillRect(879, 149 + 310 * offset / a.size(), 2, 310 * 12 / a.size(), ink);
      }
      hint = "Ввод — поиск    ↑↓ — выбор    Enter — подтвердить";
    } else {
      fade(0);
      txt(286, 100, 570, 32, "Обновить журнал                                     [ enter ]",
          over == 60 ? ink : dim, 16);

      for (int i = 0; i < 15 && i + offset < logLines.size(); i++) {
        fade(std::min(i, 9));
        txt(285, 138 + 22 * i, 584, 22, logLines[i + offset], QColor(201, 201, 201));
      }
      hint = "↑↓ — прокрутка    Ctrl+C — скопировать журнал";
    }
    fade(9);
    line(278, 486, 870, 486);
    p.setFont(Style::font(14));
    p.setPen(now() < msgUntil ? ink : dim);
    p.drawText(QRect(278, 490, 590, 59), Qt::TextWordWrap | Qt::AlignVCenter,
               now() < msgUntil ? message : hint);
    p.setOpacity(unit((t - 50) / double(opening - 50)));
    p.setClipping(false);
    p.setPen(QColor(255, 255, 255, 192));
    p.drawPath(shape);
  }
};
