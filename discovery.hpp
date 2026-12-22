#pragma once
#include <QtCore>

namespace Discovery {
const QString standard = "zapret_discord_youtube.service";

inline QString root(QString path) {
  if (!QDir::isAbsolutePath(path))
    return {};
  return QFileInfo(path).canonicalFilePath();
}

inline QString problem(QString path) {
  auto dir = root(path);
  if (dir.isEmpty() || !QFileInfo(dir + "/service.sh").isFile())
    return "Выбери папку zapret-discord-youtube-linux с service.sh";
  QFile f(dir + "/conf.env");
  if (f.symLinkTarget().size() || !f.open(QIODevice::ReadOnly))
    return "Нужен доступный обычный файл conf.env. Создай его в zapret.";
  auto bytes = f.readAll();
  if (QString::fromUtf8(bytes).toUtf8() != bytes || bytes.contains('\r') || bytes.contains('\0'))
    return "Для conf.env требуется UTF-8 с переносами строк Linux.";
  QSet<QString> keys;
  for (auto line : QString::fromUtf8(bytes).split('\n')) {
    if (line.trimmed().isEmpty() || line.trimmed().startsWith('#'))
      continue;
    auto k = line.section('=', 0, 0), v = line.section('=', 1);
    if (!QRegularExpression("^[A-Za-z_][A-Za-z_0-9]*$").match(k).hasMatch() || keys.contains(k))
      return "Неизвестный формат или повтор параметра в conf.env.";
    if (k == "strategy" || k == "gamefiltertcp" || k == "gamefilterudp" || k == "interface") {
      if (v.size() > 1 && (v.front() == '"' || v.front() == QChar(39)) && v.front() == v.back())
        v = v.mid(1, v.size() - 2);
      QString pattern = k == "strategy"    ? "^[a-zA-Z0-9_. ()+-]+[.]bat$"
                        : k == "interface" ? "^[a-zA-Z0-9_.:-]+$"
                                           : "^(true|false)$";
      if (!QRegularExpression(pattern).match(v).hasMatch())
        return "Не поддерживается значение " + k + " в conf.env.";
    }
    keys.insert(k);
  }
  for (QString k : {"interface", "strategy", "gamefiltertcp", "gamefilterudp"})
    if (!keys.contains(k))
      return "В conf.env отсутствует " + k;
  return {};
}
inline bool matches(QString path, QString wd, QString command) {
  auto dir = root(path);
  return !dir.isEmpty() && root(wd) == dir &&
         (command.contains(" " + wd + "/service.sh daemon ;") ||
          command.contains("argv[]=" + wd + "/service.sh daemon ;") ||
          command.contains(" ./service.sh daemon ;"));
}
inline QString output(QStringList args) {
  QProcess p;
  p.start("/usr/bin/systemctl", args);
  if (!p.waitForFinished(1800)) {
    p.kill();
    p.waitForFinished();
    return {};
  }
  return QString::fromUtf8(p.readAllStandardOutput());
}
inline QMap<QString, QString> services() {
  QMap<QString, QString> out;
  QStringList args = {"--system", "show", "-p", "Id,WorkingDirectory,ExecStart", standard};
  for (auto l : output({"--system", "list-unit-files", "--no-legend", "--no-pager", "*zapret*.service"})
                    .split('\n')) {
    auto name = l.simplified().section(' ', 0, 0);
    if (QRegularExpression("^[a-zA-Z0-9_.@-]*zapret[a-zA-Z0-9_.@-]*[.]service$")
            .match(name)
            .hasMatch() &&
        !name.endsWith("@.service") && !args.contains(name))
      args << name;
  }
  for (auto block : output(args).split("\n\n")) {
    QMap<QString, QString> p;
    for (auto l : block.split('\n'))
      p[l.section('=', 0, 0)] = l.section('=', 1);
    auto wd = p["WorkingDirectory"];
    if (!p["Id"].isEmpty() && matches(wd, wd, p["ExecStart"]))
      out[p["Id"]] = root(wd);
  }
  return out;
}
inline QString find(QString saved, const QMap<QString, QString> &units) {
  if (!saved.isEmpty())
    return saved;
  if (units.size() == 1)
    return units.first();
  if (units.size() > 1)
    return {};
  QStringList found;
  for (auto base : {QDir::homePath(), QDir::homePath() + "/.local/share",
                    QDir::homePath() + "/Downloads", QString("/opt"), QString("/usr/local/share")}) {
    for (auto sub : QDir(base).entryList({"*zapret*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
      auto path = root(base + "/" + sub);
      if (problem(path).isEmpty() && !found.contains(path))
        found << path;
    }
  }
  return found.size() == 1 ? found.first() : QString();
}
} // namespace Discovery
