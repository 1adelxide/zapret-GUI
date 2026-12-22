#pragma once
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>
#include <QtWidgets>

namespace Session {
inline QString config() {
  return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
}
inline const QString service = "zapret-panel-login.service";
inline QString unit() { return config() + "/systemd/user/" + service; }
inline QString desktop() { return config() + "/autostart/zapret-panel-login.desktop"; }
inline QString link() { return config() + "/systemd/user/hyprland-session.target.wants/" + service; }
inline bool enabled() { return QFileInfo::exists(desktop()) || QFileInfo::exists(link()); }
inline bool login(bool on) {
  const QByteArray tag = "# Managed by Zapret GUI\n";
  for (auto f : {desktop(), unit()}) {
    QFile existing(f);
    if (existing.exists() && (!existing.open(QIODevice::ReadOnly) || existing.readLine() != tag))
      return false;
  }
  if (QFileInfo(link()).isSymLink() && QFileInfo(link()).symLinkTarget() != unit())
    return false;
  if (!on) {
    if (QFileInfo(link()).isSymLink() && !QFile::remove(link()))
      return false;
    for (auto f : {desktop(), unit()})
      if (QFile::exists(f) && !QFile::remove(f))
        return false;
    return !enabled();
  }
  bool hypr = qEnvironmentVariableIsSet("HYPRLAND_INSTANCE_SIGNATURE") &&
              QProcess::execute("/usr/bin/systemctl",
                                {"--user", "is-active", "--quiet", "hyprland-session.target"}) == 0;
  QString target = hypr ? unit() : desktop();
  QString exe = QCoreApplication::applicationFilePath();
  if (exe.contains(QRegularExpression(R"xxx(["\\$\x60\n\r])xxx")))
    return false;
  exe.replace("%", "%%");
  QString data =
      hypr ? "[Unit]\nDescription=Zapret GUI\nPartOf=hyprland-session.target\n[Service]\nExecStart="
           : "[Desktop Entry]\nType=Application\nName=Zapret\nExec=";
  data += "\"" + exe + "\" --login\n";
  QSaveFile file(target);
  auto bytes = tag + data.toUtf8();
  if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !file.open(QIODevice::WriteOnly) ||
      file.write(bytes) != bytes.size() || !file.commit())
    return false;
  if (hypr && (!QDir().mkpath(QFileInfo(link()).absolutePath()) || !QFile::link(unit(), link()))) {
    QFile::remove(unit());
    return false;
  }
  return enabled();
}
inline bool single(QLocalServer &server, bool login) {
  auto name =
      QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/zapret-control.sock";
  server.setSocketOptions(QLocalServer::UserAccessOption);
  if (server.listen(name))
    return true;
  QLocalSocket peer;
  peer.connectToServer(name);
  if (peer.waitForConnected(400)) {
    if (!login) {
      peer.write("show");
      peer.waitForBytesWritten(400);
    }
    return false;
  }
  if (peer.error() != QLocalSocket::ConnectionRefusedError)
    return true;
  QLocalServer::removeServer(name);
  return server.listen(name);
}
} // namespace Session
