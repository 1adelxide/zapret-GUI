#pragma once
#include "release.hpp"
#include <QtNetwork>
#include <QtWidgets>

class Updates : public QDialog {
  QSettings &prefs;
  QLocalServer &server;
  QSystemTrayIcon &tray;
  QNetworkAccessManager network;
  QLabel status;
  QPlainTextEdit notes;
  QPushButton check{"Проверить"}, install{"Обновить"}, undo{"Откатить"};
  QCheckBox automatic{"Проверять при запуске"};
  QString tag, exe = QCoreApplication::applicationFilePath(), previous = exe + ".previous";
  QProcess build;
  std::unique_ptr<QTemporaryDir> temp;
  bool busy = false;
  void lock(bool value) {
    busy = value;
    check.setEnabled(!busy);
    install.setEnabled(!busy && !tag.isEmpty());
    undo.setEnabled(!busy && QFileInfo(previous).isExecutable());
  }
  void finish(QString text) {
    status.setText(text);
    lock(false);
  }
  void fetch(bool silent) {
    if (repository.isEmpty()) {
      finish("Репозиторий пока не подключён.");
      return;
    }
    if (busy)
      return;
    tag.clear();
    lock(true);
    notes.clear();
    status.setText("Проверяю GitHub…");
    QNetworkRequest req(QUrl("https://api.github.com/repos/" + repository + "/releases/latest"));
    req.setRawHeader("User-Agent", "zapret-GUI/" + version.toUtf8());
    req.setTransferTimeout(15000);
    auto reply = network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, silent] {
      reply->deleteLater();
      if (reply->error() != QNetworkReply::NoError) {
        finish(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404
                   ? "Релиз не найден."
                   : "Ошибка GitHub: " + reply->errorString());
        return;
      }
      auto obj = QJsonDocument::fromJson(reply->readAll()).object();
      auto name = obj["tag_name"].toString();
      if (!QRegularExpression("^v[0-9]+[.][0-9]+[.][0-9]+$").match(name).hasMatch()) {
        finish("Неизвестный формат версии.");
        return;
      }
      notes.setPlainText(obj["body"].toString().left(16000));
      if (QVersionNumber::fromString(name.mid(1)) <= QVersionNumber::fromString(version)) {
        finish("Установлена актуальная версия.");
        return;
      }
      tag = name;
      finish("Доступна версия " + tag);
      if (silent)
        tray.showMessage("Zapret", "Доступна " + tag + ". Открой «Обновления» в меню трея.");
    });
  }
  bool copyBinary(QString src, QString dst) {
    QFile in(src);
    QSaveFile out(dst);
    if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly))
      return false;
    auto bytes = in.readAll();
    return !bytes.isEmpty() &&
           bytes.startsWith("\x7f"
                            "ELF") &&
           bytes.size() == in.size() && out.write(bytes) == bytes.size() &&
           out.setPermissions(in.permissions()) && out.commit();
  }
  void replace(QString src) {
    auto backup = exe + ".previous";
    if (!copyBinary(exe, backup) || !copyBinary(src, exe)) {
      finish("Ошибка записи. Текущая версия сохранена.");
      return;
    }
    auto socket = server.fullServerName();
    server.close();
    if (QProcess::startDetached(exe, {}))
      QCoreApplication::exit();
    else {
      server.listen(socket);
      bool ok = copyBinary(backup, exe);
      finish(ok ? "Запуск не удался. Возвращена старая версия."
                : "Ошибка запуска. Копия сохранена в " + backup);
    }
  }
  void begin(bool rollback) {
    if (busy || (!rollback && tag.isEmpty()))
      return;
    if (QMessageBox::question(
            this, "Zapret",
            rollback ? "Вернуть предыдущую версию панели?"
                     : "Скачать исходники " + tag + " из " + repository +
                           ", собрать и перезапустить панель? Несохранённые изменения будут потеряны.",
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
      return;
    temp = std::make_unique<QTemporaryDir>();
    if (!temp->isValid()) {
      finish("Нет доступа к временной папке.");
      return;
    }
    lock(true);
    if (rollback) {
      auto path = temp->filePath("restore");
      if (!QFile::copy(previous, path)) {
        finish("Не удалось прочитать копию.");
        return;
      }
      replace(path);
      return;
    }
    status.setText("Загружаю и собираю " + tag + "…");
    build.setWorkingDirectory(temp->path());
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("GIT_TERMINAL_PROMPT", "0");
    build.setProcessEnvironment(env);
    build.start("/usr/bin/bash", {"-ec", R"script(
git clone --quiet --depth 1 --branch "$1" -- "https://github.com/$2.git" source
cd source
rcc="$(pkg-config --variable=libexecdir Qt6Core)/rcc"
if [[ ! -x "$rcc" ]]; then rcc=$(command -v rcc6 || command -v rcc-qt6 || command -v rcc); fi
"$rcc" -name fonts fonts.qrc -o ../fonts.cpp
g++ -std=c++20 -O2 -fPIC zapret.cpp ../fonts.cpp -o ../panel $(pkg-config --cflags --libs Qt6Widgets Qt6Network)
)script",
                                  "zapret-update", tag, repository});
  }

public:
  Updates(QWidget *parent, QSettings &settings, QLocalServer &socket, QSystemTrayIcon &icon)
      : QDialog(parent), prefs(settings), server(socket), tray(icon) {
    setWindowTitle("Zapret · Обновления");
    setModal(true);
    resize(550, 360);
    setFont(Style::font(16));
    setStyleSheet("QWidget{background:#101010;color:#eee} QPushButton,QPlainTextEdit{border:1px solid "
                  "#555;padding:8px}QPushButton:hover{background:#333} "
                  "QPushButton:disabled{color:#777}QCheckBox::indicator{border:1px solid "
                  "#aaa;}QCheckBox::indicator:checked{background:white}");
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 20, 22, 20);
    auto title = new QLabel("Zapret   /   v" + version);
    title->setFont(Style::font(26, true));
    layout->addWidget(title);
    layout->addWidget(new QLabel("github.com/" + repository));
    automatic.setChecked(prefs.value("checkUpdates", true).toBool());
    layout->addWidget(&automatic);
    status.setWordWrap(true);
    status.setTextFormat(Qt::PlainText);
    layout->addWidget(&status);
    notes.setReadOnly(true);
    layout->addWidget(&notes);
    auto buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    for (auto button : {&check, &install, &undo})
      buttons->addWidget(button);
    connect(&automatic, &QCheckBox::toggled, this,
            [this](bool on) { prefs.setValue("checkUpdates", on); });
    connect(&check, &QPushButton::clicked, this, [this] { fetch(false); });
    connect(&install, &QPushButton::clicked, this, [this] { begin(false); });
    connect(&undo, &QPushButton::clicked, this, [this] { begin(true); });
    connect(&build, &QProcess::finished, this, [this](int code) {
      if (code) {
        notes.setPlainText(QString::fromUtf8(build.readAllStandardError()).right(2500));
        finish("Сборка не удалась. Версия сохранена.");
      } else
        replace(temp->filePath("panel"));
    });
    connect(&build, &QProcess::errorOccurred, this, [this](auto) { finish(build.errorString()); });
    lock(false);
    if (automatic.isChecked())
      QTimer::singleShot(3000, this, [this] { fetch(true); });
  }
};
