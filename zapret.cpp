#include "discovery.hpp"
#include "glyph.hpp"
#include "session.hpp"
#include "updates.hpp"
#include <QNetworkInterface>
#include <QProcess>
#include <QSaveFile>
#include <QtWidgets>

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  Style::loadFonts();
  app.setDesktopFileName("zapret-control");
  const bool login = app.arguments().contains("--login");
  QLocalServer server;
  if (!Session::single(server, login))
    return 0;
  app.setQuitOnLastWindowClosed(false);
  QSettings prefs("ZapretGUI", "Zapret");
  auto units = Discovery::services();
  QString path = Discovery::find(prefs.value("directory").toString(), units);
  auto pick = [&](QWidget *parent) {
    for (;;) {
      auto folder = QFileDialog::getExistingDirectory(parent, "Папка zapret с service.sh и conf.env",
                                                      path.isEmpty() ? QDir::homePath() : path);
      if (folder.isEmpty())
        return false;
      auto error = Discovery::problem(folder);
      if (!error.isEmpty()) {
        QMessageBox::warning(parent, "Zapret", error);
        continue;
      }
      path = Discovery::root(folder);
      prefs.setValue("directory", path);
      prefs.sync();
      return true;
    }
  };
  auto error = Discovery::problem(path);
  if (!error.isEmpty()) {
    QMessageBox::information(
        nullptr, "Zapret",
        error +
            "\nПанель поддерживает zapret-discord-youtube-linux. Выбери папку совместимой установки.");
    if (!pick(nullptr))
      return 0;
  }
  QString dir = path + "/", file = dir + "conf.env", unit = units.key(path, Discovery::standard);
  QWidget model;
  auto service = new QVBoxLayout(&model);
  auto widget = [&](auto *item) {
    service->addWidget(item);
    return item;
  };
  auto button = [&] { return widget(new QPushButton); };
  auto status = widget(new QLabel), notice = widget(new QLabel);
  auto nav = widget(new QListWidget);
  nav->addItems({"Сервис", "Стратегии", "Журнал", "Запуск"});
  auto start = button(), stop = button(), restart = button(), choose = button(), reset = button(),
       save = button(), apply = button(), select = button(), refresh = button();
  auto iface = widget(new QComboBox);
  auto tcp = widget(new QCheckBox), udp = widget(new QCheckBox);
  auto search = widget(new QLineEdit);
  auto list = widget(new QListWidget);
  auto journal = widget(new QPlainTextEdit);
  auto detail = widget(new QLabel);
  auto install = button();
  install->hide();
  Panel w({status, detail, notice,  nav,     list,   iface, tcp,  udp,   search, journal,
           start,  stop,   restart, install, choose, reset, save, apply, select, refresh});
  QProcess log, state, action;
  auto boot = w.options[0], automatic = w.options[1], hidden = w.options[2], minimize = w.options[3];
  boot->setEnabled(false);
  automatic->setChecked(Session::enabled());
  hidden->setChecked(prefs.value("hidden", false).toBool());
  hidden->setEnabled(automatic->isChecked());
  minimize->setChecked(prefs.value("minimize", false).toBool());
  QObject::connect(automatic, &QCheckBox::clicked, [&](bool on) {
    bool ok = Session::login(on);
    automatic->setChecked(Session::enabled());
    hidden->setEnabled(automatic->isChecked());
    notice->setText(ok ? (on ? "Панель запустится при следующем входе." : "Автозапуск панели отключён.")
                       : "Не удалось обновить автозапуск. Проверь права в ~/.config.");
  });
  for (auto b : {hidden, minimize})
    QObject::connect(b, &QCheckBox::clicked, [&, b](bool on) {
      prefs.setValue(b == hidden ? "hidden" : "minimize", on);
      prefs.sync();
      if (prefs.status() != QSettings::NoError) {
        b->setChecked(!on);
        notice->setText("Не удалось сохранить настройку.");
      } else if (on && !QSystemTrayIcon::isSystemTrayAvailable())
        notice->setText("Трей недоступен. Окно останется доступным через меню.");
    });
  bool enabledAtBoot = false;

  QObject::connect(refresh, &QPushButton::clicked, [&] {
    if (!log.isOpen())
      log.start("journalctl", {"-b", "-u", unit, "-n", "80", "--no-pager", "-o", "short"});
  });
  log.setProcessChannelMode(QProcess::MergedChannels);
  QObject::connect(&log, &QProcess::finished, [&] {
    journal->setPlainText(QString::fromUtf8(log.readAll()));
    journal->moveCursor(QTextCursor::End);
    log.close();
  });
  QObject::connect(nav, &QListWidget::currentRowChanged, [&](int i) {
    if (i == 2)
      refresh->click();
  });
  nav->setCurrentRow(0);
  QObject::connect(choose, &QPushButton::clicked, [&] {
    nav->setCurrentRow(1);
    search->setFocus();
  });
  QObject::connect(search, &QLineEdit::textChanged, [&](QString s) {
    list->setCurrentRow(-1);
    for (int i = 0; i < list->count(); ++i) {
      auto item = list->item(i);
      item->setHidden(!item->text().contains(s, Qt::CaseInsensitive));
      if (!item->isHidden() && !list->currentItem())
        list->setCurrentItem(item);
    }
  });
  QString selected;
  QObject::connect(select, &QPushButton::clicked, [&] {
    if (auto item = list->currentItem()) {
      selected = item->text();
      choose->setText(selected + "   >");
      nav->setCurrentRow(0);
      notice->setText("Выбор ещё не сохранён.");
    }
  });
  QObject::connect(list, &QListWidget::itemActivated, select, &QPushButton::click);
  QObject::connect(search, &QLineEdit::returnPressed, select, &QPushButton::click);
  QByteArray original;
  auto load = [&] {
    QFile f(file);
    auto error = Discovery::problem(path);
    if (!error.isEmpty()) {
      original.clear();
      notice->setText(error);
      return;
    }
    if (!f.open(QIODevice::ReadOnly)) {
      notice->setText(f.errorString());
      original.clear();
      return;
    }
    original = f.readAll();
    QMap<QString, QString> values;
    for (auto l : QString::fromUtf8(original).split('\n'))
      values[l.section('=', 0, 0)] = l.section('=', 1).trimmed().remove('"').remove(QChar(39));
    selected = values["strategy"];
    choose->setText(selected + "   >");
    tcp->setChecked(values["gamefiltertcp"] == "true");
    udp->setChecked(values["gamefilterudp"] == "true");
    iface->clear();
    iface->addItem("any");
    for (auto n : QNetworkInterface::allInterfaces())
      iface->addItem(n.name());
    iface->setCurrentIndex(iface->findText(values["interface"]));
    QStringList files =
        QDir(dir + "custom-strategies").entryList({"*.bat"}, QDir::Files | QDir::NoSymLinks);
    files += QDir(dir + "zapret-latest")
                 .entryList({"general*.bat", "discord*.bat"}, QDir::Files | QDir::NoSymLinks);
    files.removeDuplicates();
    files.sort();
    search->clear();
    list->clear();
    list->addItems(files);
    list->setCurrentRow(files.indexOf(selected));
  };
  load();
  QObject::connect(reset, &QPushButton::clicked, [&] {
    notice->setText("Загружаю настройки с диска");
    load();
    notice->setText(original.isEmpty() ? "Ошибка чтения conf.env" : "Настройки загружены с диска");
  });
  QProcess agent;
  QString operation, pid, previous;
  QTimer timer;
  int checks = 0;
  auto controls = service->parentWidget();

  install->hide();
  bool missing = false;
  QObject::connect(install, &QPushButton::clicked, [&] {
    if (!missing || !Discovery::problem(path).isEmpty())
      return;
    if (QMessageBox::question(
            &w, "Zapret",
            "Установить системную службу и включить автозапуск с помощью " + dir + "service.sh?",
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
      return;
    if (!QProcess::startDetached("/usr/bin/kitty",
                                 {"--hold", "/usr/bin/bash", dir + "service.sh", "service", "install"},
                                 dir))
      notice->setText("Не удалось открыть Kitty для установки службы.");
  });
  w.pickFolder = [&] {
    if (!controls->isEnabled() || state.state() != QProcess::NotRunning ||
        log.state() != QProcess::NotRunning) {
      notice->setText("Дождись завершения текущей операции.");
      w.sync();
      return;
    }
    timer.stop();
    if (pick(&w)) {
      units = Discovery::services();
      dir = path + "/";
      file = dir + "conf.env";
      unit = units.key(path, Discovery::standard);
      start->setEnabled(false);
      stop->setEnabled(false);
      restart->setEnabled(false);
      apply->setEnabled(false);
      install->hide();
      journal->clear();
      load();
      nav->setCurrentRow(0);
      notice->setText("Папка: " + path);
      w.sync();
    }
    timer.start(500);
  };
  auto poll = [&] {
    if (state.state() == QProcess::NotRunning)
      state.start(
          "/usr/bin/systemctl",
          {"--system", "show", "-p",
           "LoadState,UnitFileState,ActiveState,MainPID,ControlGroup,WorkingDirectory,ExecStart",
           unit});
  };
  auto finish = [&](QString message) {
    timer.setInterval(3000);
    checks = 0;
    controls->setEnabled(true);
    notice->setText(message);
  };
  QObject::connect(&state, &QProcess::finished, [&](int code) {
    QMap<QString, QString> props;
    for (auto l : QString::fromUtf8(state.readAllStandardOutput()).split('\n'))
      props[l.section('=', 0, 0)] = l.section('=', 1);
    auto s = props["ActiveState"], group = props["ControlGroup"];
    pid = props["MainPID"];
    bool restored = missing && props["LoadState"] == "loaded";
    missing = props["LoadState"] == "not-found";
    install->setVisible(missing);
    if (!checks)
      timer.setInterval(3000);
    bool mismatch = props["LoadState"] == "loaded" &&
                    !Discovery::matches(path, props["WorkingDirectory"], props["ExecStart"]);
    bool loaded = !code && !mismatch && props["LoadState"] == "loaded";
    apply->setEnabled(loaded);
    auto mode = props["UnitFileState"];
    enabledAtBoot = mode == "enabled";
    boot->setChecked(enabledAtBoot);
    boot->setEnabled(loaded && controls->isEnabled() && (enabledAtBoot || mode == "disabled"));
    if (checks && (operation == "enable" || operation == "disable")) {
      if (loaded && enabledAtBoot == (operation == "enable"))
        finish(enabledAtBoot ? "Автозапуск службы включён." : "Автозапуск службы отключён.");
      else
        finish("Проверь состояние автозапуска службы.");
      boot->setEnabled(loaded && (enabledAtBoot || mode == "disabled"));
    }
    if (!loaded) {
      start->setEnabled(false);
      stop->setEnabled(false);
      restart->setEnabled(false);
      status->setText(missing ? "× нет службы" : "? недоступно");
      detail->setText(mismatch  ? "Служба относится к другой папке или сборке. Проверь F2."
                      : missing ? "Служба zapret не установлена"
                                : "Проверь systemd. " + props["LoadState"]);
      if (checks)
        finish("Команду не удалось подтвердить.");
      return;
    }
    if (restored && !checks)
      notice->setText("Служба обнаружена. Управление доступно.");
    bool off = s == "inactive" && pid == "0", active = s == "active" && pid != "0";
    QString worker;
    if (active && group.startsWith('/')) {
      QFile members("/sys/fs/cgroup" + group + "/cgroup.procs");
      if (members.open(QIODevice::ReadOnly)) {
        for (auto id : members.readAll().trimmed().split('\n')) {
          QFile name("/proc/" + QString::fromLatin1(id) + "/comm");
          if (name.open(QIODevice::ReadOnly) && name.readAll().trimmed().startsWith("nfqws"))
            worker = QString::fromLatin1(id);
        }
      }
    }
    bool ready = active && !worker.isEmpty();
    status->setText(ready           ? "● работает"
                    : off           ? "○ остановлен"
                    : active        ? "… жду nfqws"
                    : s == "failed" ? "× ошибка"
                                    : "? " + s);
    detail->setText(off      ? "Служба остановлена"
                    : active ? "Служба PID " + pid + "   /   nfqws " +
                                   (ready ? "PID " + worker : "не обнаружен")
                    : code   ? "Нет связи с systemd"
                             : s);
    start->setEnabled(off || s == "failed");
    stop->setEnabled(active || s == "activating");
    restart->setEnabled(active);
    if (!checks)
      return;
    bool stopping = operation == "stop";
    if (code || s == "failed")
      finish("Не удалось подтвердить действие. Открой «Журнал».");
    else if (stopping && off)
      finish("Остановлено в " + QTime::currentTime().toString("HH:mm:ss"));
    else if (!stopping && ready && (operation != "restart" || pid != previous))
      finish((operation == "restart" ? "Перезапущено. PID " + previous + " → " + pid
                                     : "Запущено. PID " + pid) +
             "  /  " + QTime::currentTime().toString("HH:mm:ss"));
    else if (++checks > 12)
      finish("Результат не подтверждён. Проверь «Журнал».");
  });
  QObject::connect(&timer, &QTimer::timeout, poll);
  timer.start(3000);
  poll();
  bool retried = false;
  auto authorize = [&] {
    if (!QFileInfo::exists("/usr/bin/pkexec")) {
      finish("Для управления службой установи pkexec и агент polkit.");
      return;
    }
    notice->setText("Подтверди действие в системном окне.");
    action.start("/usr/bin/pkexec", {"/usr/bin/systemctl", "--system", operation, unit});
  };
  auto done = [&](QString message) {
    service->parentWidget()->setEnabled(true);
    notice->setText(message);
    poll();
  };
  QObject::connect(&agent, &QProcess::finished, [&](int code) {
    if (code)
      done("Не удалось запустить графический запрос пароля KDE.");
    else
      QTimer::singleShot(400, &w, authorize);
  });
  QObject::connect(&agent, &QProcess::errorOccurred, [&](auto) { done(agent.errorString()); });
  QObject::connect(&action, &QProcess::finished, [&](int code) {
    auto error = QString::fromUtf8(action.readAllStandardError());
    if (code && !retried && error.contains("/dev/tty")) {
      retried = true;
      notice->setText("Запускаю графический запрос пароля…");
      agent.start("/usr/bin/systemctl", {"--user", "start", "plasma-polkit-agent.service"});
      return;
    }
    if (!code) {
      timer.setInterval(1000);
      checks = 1;
      notice->setText("Проверяю результат…");
      QTimer::singleShot(900, &w, poll);
    } else if (error.contains("/dev/tty"))
      done("Графический запрос пароля недоступен.");
    else if (code == 126)
      done("Авторизация отменена.");
    else
      done("Не удалось выполнить команду. " + error.left(140));
  });
  QObject::connect(&action, &QProcess::errorOccurred, [&](auto) { done(action.errorString()); });
  auto run = [&](QString op) {
    boot->setEnabled(false);
    service->parentWidget()->setEnabled(false);
    previous = pid;
    operation = op;
    retried = false;
    authorize();
  };

  QObject::connect(boot, &QCheckBox::clicked, [&](bool on) {
    boot->setChecked(enabledAtBoot);
    run(on ? "enable" : "disable");
  });
  QObject::connect(stop, &QPushButton::clicked, [&] { run("stop"); });

  auto write = [&](QString op) {
    QFile f(file);
    if (!Discovery::problem(path).isEmpty() || Discovery::root(dir) != path) {
      notice->setText("Папка или формат конфигурации изменились. Проверь F2.");
      return;
    }
    if (original.isEmpty() || !f.open(QIODevice::ReadOnly) || f.readAll() != original) {
      notice->setText("Конфиг изменился или недоступен. Нажми «Сбросить выбор».");
      return;
    }
    if (iface->currentIndex() < 0 ||
        !QRegularExpression("^[a-zA-Z0-9_.:-]+$").match(iface->currentText()).hasMatch() ||
        list->findItems(selected, Qt::MatchExactly).isEmpty() ||
        !QRegularExpression("^[a-zA-Z0-9_. ()+-]+[.]bat$").match(selected).hasMatch()) {
      notice->setText("Проверь интерфейс и выбери доступную стратегию.");
      return;
    }
    QMap<QString, QString> changes = {{"strategy", "\"" + selected + "\""},
                                      {"interface", iface->currentText()},
                                      {"gamefiltertcp", tcp->isChecked() ? "true" : "false"},
                                      {"gamefilterudp", udp->isChecked() ? "true" : "false"}};
    auto lines = QString::fromUtf8(original).split('\n');
    for (auto &l : lines) {
      auto k = l.section('=', 0, 0);
      if (changes.contains(k))
        l = k + "=" + changes.take(k);
    }
    auto data = lines.join('\n').toUtf8();
    if (!changes.isEmpty()) {
      notice->setText("Неполный conf.env. Сохранение отменено.");
      return;
    }
    if (data != original) {
      if (!QFileInfo(file).isWritable() ||
          QFileInfo(file).ownerId() != QFileInfo(QDir::homePath()).ownerId()) {
        notice->setText("Нет прав на изменение conf.env. Обратись к владельцу установки.");
        return;
      }
      if ((op == "start" || op == "restart") && !w.confirm())
        return;
      QSaveFile out(file);
      if (!f.copy(file + ".backup-" + QString::number(QDateTime::currentMSecsSinceEpoch())) ||
          !out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        notice->setText("Не удалось создать копию или сохранить conf.env");
        return;
      }
      original = data;
    }
    notice->setText("Сохранено. Настройки вступят в силу при следующем запуске службы.");
    if (!op.isEmpty())
      run(op == "apply" ? "restart" : op);
  };
  QObject::connect(save, &QPushButton::clicked, [&] { write(""); });
  QObject::connect(apply, &QPushButton::clicked, [&] { write("apply"); });
  QObject::connect(start, &QPushButton::clicked, [&] { write("start"); });
  QObject::connect(restart, &QPushButton::clicked, [&] { write("restart"); });
  QObject::connect(&state, &QProcess::finished, &w, [&] { w.sync(); });
  QObject::connect(&action, &QProcess::finished, &w, [&] { w.sync(); });
  start->setEnabled(false);
  stop->setEnabled(false);
  restart->setEnabled(false);
  apply->setEnabled(false);
  w.sync();
  QIcon icon(QCoreApplication::applicationDirPath() + "/zapret.png");
  if (icon.isNull())
    icon = QIcon::fromTheme("network-workgroup");
  app.setWindowIcon(icon);
  QMenu menu;
  QSystemTrayIcon tray(icon);
  Updates updates(&w, prefs, server, tray);
  w.openUpdates = [&] {
    if (!controls->isEnabled())
      return;
    if (!w.isVisible())
      w.restore();
    updates.show();
    updates.raise();
    updates.activateWindow();
  };
  menu.addAction("Обновления", &w, w.openUpdates);
  tray.setToolTip("Zapret");
  auto showPanel = [&] {
    w.restore();
    poll();
  };
  menu.addAction("Открыть Zapret", &w, showPanel);
  menu.addSeparator();
  auto trayStart = menu.addAction("Запустить"), trayStop = menu.addAction("Остановить"),
       trayRestart = menu.addAction("Перезапустить");
  auto updateTray = [&] {
    tray.setToolTip("Zapret · " + status->text());
    trayStart->setEnabled(start->isEnabled() && install->isHidden());
    trayStop->setEnabled(stop->isEnabled() && install->isHidden());
    trayRestart->setEnabled(restart->isEnabled() && install->isHidden());
  };
  auto fromTray = [&](QString op) {
    if (!controls->isEnabled())
      return;
    run(op);
    updateTray();
  };
  QObject::connect(trayStart, &QAction::triggered, [&] { fromTray("start"); });
  QObject::connect(trayStop, &QAction::triggered, [&] { fromTray("stop"); });
  QObject::connect(trayRestart, &QAction::triggered, [&] { fromTray("restart"); });
  menu.addSeparator();
  menu.addAction("Выйти из панели", &app, [] { QCoreApplication::exit(0); });
  tray.setContextMenu(&menu);
  QObject::connect(&tray, &QSystemTrayIcon::activated, [&](QSystemTrayIcon::ActivationReason why) {
    if (why == QSystemTrayIcon::Trigger || why == QSystemTrayIcon::DoubleClick)
      showPanel();
  });
  QObject::connect(&server, &QLocalServer::newConnection, [&] {
    while (auto peer = server.nextPendingConnection()) {
      auto read = [&, peer] {
        if (peer->readAll() == "show")
          showPanel();
      };
      QObject::connect(peer, &QLocalSocket::readyRead, &w, read);
      QObject::connect(peer, &QLocalSocket::disconnected, peer, &QObject::deleteLater);
      if (peer->bytesAvailable())
        read();
    }
  });
  QObject::connect(&state, &QProcess::finished, &w, updateTray);
  QObject::connect(&action, &QProcess::finished, &w, [&](int code) {
    if (code && !w.isVisible())
      showPanel();
    updateTray();
  });
  QObject::connect(&menu, &QMenu::aboutToShow, &w, updateTray);
  auto hasTray = [&] {
    return !icon.isNull() && tray.isVisible() && QSystemTrayIcon::isSystemTrayAvailable();
  };
  w.keepTray = [&] { return minimize->isChecked() && hasTray(); };
  updateTray();
  tray.show();
  if (login && hidden->isChecked()) {
    QTimer::singleShot(4000, &w, [&] {
      if (!hasTray())
        showPanel();
    });
  } else
    w.show();
  return app.exec();
}