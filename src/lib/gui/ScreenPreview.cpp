/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ScreenPreview.h"

#include "common/Settings.h"
#include "gui/TlsUtility.h"
#include "net/FingerprintDatabase.h"

#include <QBuffer>
#include <QCloseEvent>
#include <QCursor>
#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QScreen>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>
#include <QtEndian>

#include <algorithm>

namespace deskflow::gui::preview {

QByteArray encode(Msg type, const QByteArray &payload)
{
  QByteArray out(4, Qt::Uninitialized);
  qToBigEndian(static_cast<quint32>(payload.size() + 1), out.data());
  out.append(static_cast<char>(type));
  out.append(payload);
  return out;
}

bool decode(QByteArray &buffer, QList<QPair<Msg, QByteArray>> &out)
{
  while (buffer.size() >= 4) {
    const auto length = qFromBigEndian<quint32>(buffer.constData());
    if (length == 0 || length > static_cast<quint32>(kMaxMessage))
      return false;
    if (static_cast<quint64>(buffer.size()) < 4 + length)
      return true;
    out.append({static_cast<Msg>(buffer.at(4)), buffer.mid(5, length - 1)});
    buffer.remove(0, 4 + length);
  }
  return true;
}

QImage composeFrame(const QImage &grab, const QSize &logicalSize, const QPoint &cursorPos)
{
  if (grab.isNull() || logicalSize.isEmpty())
    return {};

  // keep the grab's physical pixels (HiDPI / Windows scaling), only shrink when larger than kFrameSize
  auto frame = grab.convertToFormat(QImage::Format_RGB32);
  if (frame.width() > kFrameSize.width() || frame.height() > kFrameSize.height())
    frame = frame.scaled(kFrameSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  const qreal scale = qreal(frame.width()) / logicalSize.width();

  // screen grabs do not include the cursor, so draw a plain arrow where it is, sized like the real one
  const QPointF tip = QPointF(cursorPos) * scale;
  if (!QRectF(frame.rect()).contains(tip))
    return frame;
  static const QPolygonF arrow{{0, 0}, {0, 16}, {4, 12}, {7, 18}, {9, 17}, {6, 11}, {11, 11}};
  QPainter painter(&frame);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.translate(tip);
  painter.scale(std::max<qreal>(1, scale), std::max<qreal>(1, scale));
  painter.setPen(QPen(Qt::black, 1));
  painter.setBrush(Qt::white);
  painter.drawPolygon(arrow);
  return frame;
}

quint16 port()
{
  return static_cast<quint16>(Settings::value(Settings::Core::Port).toInt() + 1);
}

static bool loadLocalCert(QSslConfiguration &config)
{
  const auto path = Settings::value(Settings::Security::Certificate).toString();
  QFile file(path);
  const auto certs = QSslCertificate::fromPath(path);
  if (certs.isEmpty() || !file.open(QFile::ReadOnly)) {
    qWarning() << "screen preview: unable to read tls certificate:" << path;
    return false;
  }
  config.setLocalCertificate(certs.first());
  config.setPrivateKey(QSslKey(&file, QSsl::Rsa));
  // peers use self-signed certs; identity is checked against the fingerprint database instead
  config.setPeerVerifyMode(QSslSocket::VerifyNone);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

PreviewWindow::PreviewWindow(const QString &name)
{
  setAttribute(Qt::WA_DeleteOnClose);
  //: %1 is the computer name, the window only shows the screen and never sends input
  setWindowTitle(tr("%1 — View only").arg(name));
  setAccessibleName(windowTitle());
  setMinimumSize(320, 180);
  resize(960, 540);
}

void PreviewWindow::setFrame(const QImage &frame)
{
  m_frame = frame;
  m_status.clear();
  update();
}

void PreviewWindow::setStatus(const QString &status)
{
  m_frame = {};
  m_status = status;
  setAccessibleDescription(status);
  update();
}

void PreviewWindow::paintEvent(QPaintEvent *)
{
  QPainter painter(this);
  painter.fillRect(rect(), Qt::black);
  if (m_frame.isNull()) {
    painter.setPen(Qt::white);
    painter.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, m_status);
    return;
  }
  painter.setRenderHint(QPainter::SmoothPixmapTransform);
  QRect target({}, m_frame.size().scaled(size(), Qt::KeepAspectRatio));
  target.moveCenter(rect().center());
  painter.drawImage(target, m_frame);
}

void PreviewWindow::closeEvent(QCloseEvent *e)
{
  Q_EMIT closed();
  e->accept();
}

// ---------------------------------------------------------------------------------------------------------------------

PreviewViewer::PreviewViewer(QObject *parent) : QObject(parent)
{
  // empty
}

void PreviewViewer::start()
{
  if (m_server)
    return;

  if (TlsUtility::isEnabled()) {
    QSslConfiguration config = QSslConfiguration::defaultConfiguration();
    if (!loadLocalCert(config))
      return;
    auto server = new QSslServer(this);
    server->setSslConfiguration(config);
    connect(server, &QSslServer::errorOccurred, this, [](QSslSocket *socket, QAbstractSocket::SocketError) {
      qWarning() << "screen preview: tls error from" << socket->peerAddress() << socket->errorString();
    });
    connect(server, &QSslServer::handshakeInterruptedOnError, this, [](QSslSocket *, const QSslError &error) {
      qWarning() << "screen preview: tls handshake failed:" << error.errorString();
    });
    m_server = server;
  } else {
    m_server = new QTcpServer(this);
  }

  connect(m_server, &QTcpServer::pendingConnectionAvailable, this, [this] {
    while (auto socket = m_server->nextPendingConnection())
      accept(socket);
  });

  const auto iface = Settings::value(Settings::Core::Interface).toString();
  const QHostAddress address = iface.isEmpty() ? QHostAddress(QHostAddress::Any) : QHostAddress(iface);
  if (!m_server->listen(address, port())) {
    qWarning() << "screen preview: unable to listen on port" << port() << m_server->errorString();
    m_server->deleteLater();
    m_server = nullptr;
    return;
  }
  qInfo() << "screen preview: listening on port" << port();
}

void PreviewViewer::stop()
{
  for (const auto &name : m_sources.keys())
    dropSource(name, tr("Disconnected"));
  if (m_server) {
    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
  }
}

void PreviewViewer::setConnectedClients(const QStringList &clients)
{
  m_connectedClients = clients;
  for (const auto &name : m_sources.keys()) {
    if (!clients.contains(name))
      dropSource(name, tr("%1 disconnected").arg(name));
  }
}

QStringList PreviewViewer::sharingClients() const
{
  auto names = m_sources.keys();
  names.sort();
  return names;
}

void PreviewViewer::view(const QString &name)
{
  if (auto window = m_windows.value(name)) {
    window->showNormal();
    window->raise();
    window->activateWindow();
    return;
  }

  auto window = new PreviewWindow(name);
  m_windows.insert(name, window);
  connect(window, &PreviewWindow::closed, this, [this, name] {
    m_windows.remove(name);
    if (auto socket = m_sources.value(name))
      socket->write(encode(Msg::Stop));
  });

  if (auto socket = m_sources.value(name)) {
    window->setStatus(tr("Waiting for the screen of %1…").arg(name));
    socket->write(encode(Msg::Start));
  } else {
    window->setStatus(tr("%1 is not sharing its screen.").arg(name));
  }
  window->show();
}

void PreviewViewer::accept(QTcpSocket *socket)
{
  // a source that does not say hello in time is dropped
  QTimer::singleShot(5000, socket, [socket] {
    if (socket->property("name").isNull())
      socket->abort();
  });
  connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
  connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
    const auto name = socket->property("name").toString();
    if (!name.isEmpty() && m_sources.value(name) == socket)
      dropSource(name, tr("%1 stopped sharing its screen.").arg(name));
    socket->deleteLater();
  });
}

void PreviewViewer::read(QTcpSocket *socket)
{
  auto buffer = socket->property("buffer").toByteArray() + socket->readAll();
  QList<QPair<Msg, QByteArray>> messages;
  const bool valid = decode(buffer, messages);
  socket->setProperty("buffer", buffer);
  if (!valid) {
    qWarning() << "screen preview: invalid data from" << socket->peerAddress();
    socket->abort();
    return;
  }

  for (const auto &[type, payload] : std::as_const(messages)) {
    auto name = socket->property("name").toString();
    if (type == Msg::Hello && name.isEmpty()) {
      name = QString::fromUtf8(payload);
      // shortcut: the source is trusted by name only (it must be a connected client),
      // check the peer certificate when Windows/Schannel can request client certs.
      if (!m_connectedClients.contains(name)) {
        qWarning() << "screen preview: rejected unknown computer" << name;
        socket->abort();
        return;
      }
      if (auto old = m_sources.value(name))
        old->abort();
      qInfo().noquote() << "screen preview:" << name << "is sharing its screen";
      socket->setProperty("name", name);
      m_sources.insert(name, socket);
      Q_EMIT sharingClientsChanged();
      if (auto window = m_windows.value(name)) {
        window->setStatus(tr("Waiting for the screen of %1…").arg(name));
        socket->write(encode(Msg::Start));
      }
    } else if (type == Msg::Frame && !name.isEmpty()) {
      // shortcut: jpeg decode runs on the ui thread (~few ms at 720p), move to a worker if it shows up in profiles
      if (auto window = m_windows.value(name); window && !payload.isEmpty())
        window->setFrame(QImage::fromData(payload, "JPG"));
    }
  }
}

void PreviewViewer::dropSource(const QString &name, const QString &status)
{
  if (auto socket = m_sources.take(name)) {
    socket->setProperty("name", {});
    socket->abort();
  }
  if (auto window = m_windows.value(name))
    window->setStatus(status);
  Q_EMIT sharingClientsChanged();
}

// ---------------------------------------------------------------------------------------------------------------------

PreviewSource::PreviewSource(QObject *parent) : QObject(parent)
{
  m_timer.setInterval(kFrameIntervalMs);
  connect(&m_timer, &QTimer::timeout, this, &PreviewSource::sendFrame);
  m_retry.setSingleShot(true);
  m_retry.setInterval(3000);
  connect(&m_retry, &QTimer::timeout, this, [this] { start(m_host, m_name); });
}

void PreviewSource::start(const QString &host, const QString &name)
{
  if (m_socket || host.isEmpty())
    return;
  if (m_host.isEmpty()) // fresh start, not a retry
    qInfo().noquote() << "screen preview: sharing screen with" << QStringLiteral("%1:%2").arg(host).arg(port());
  m_host = host;
  m_name = name;
  m_buffer.clear();

  m_socket = new QSslSocket(this);
  auto socket = m_socket;
  connect(socket, &QSslSocket::readyRead, this, &PreviewSource::read);
  const auto drop = [this, socket] {
    if (socket != m_socket)
      return;
    // log once per distinct error so the 3s retry does not flood the log
    if (const auto error = socket->errorString(); error != m_lastError) {
      m_lastError = error;
      qWarning().noquote() << "screen preview: connection to" << m_host << "failed:" << error;
    }
    m_timer.stop();
    setViewing(false);
    m_socket->deleteLater();
    m_socket = nullptr;
    m_retry.start();
  };
  connect(socket, &QSslSocket::disconnected, this, drop);
  connect(socket, &QSslSocket::errorOccurred, this, drop);

  if (TlsUtility::isEnabled()) {
    QSslConfiguration config = QSslConfiguration::defaultConfiguration();
    if (!loadLocalCert(config)) {
      stop();
      return;
    }
    socket->setSslConfiguration(config);
    connect(socket, &QSslSocket::encrypted, this, [this, socket] {
      FingerprintDatabase db;
      db.read(Settings::tlsTrustedServersDb());
      const auto digest = socket->peerCertificate().digest(QCryptographicHash::Sha256);
      if (!db.isTrusted({QCryptographicHash::Sha256, digest})) {
        qWarning() << "screen preview: server fingerprint is not trusted, not sharing the screen";
        socket->abort();
        return;
      }
      m_lastError.clear();
      connected();
    });
    socket->connectToHostEncrypted(host, port());
  } else {
    connect(socket, &QSslSocket::connected, this, [this] {
      m_lastError.clear();
      connected();
    });
    socket->connectToHost(host, port());
  }
}

void PreviewSource::stop()
{
  m_host.clear();
  m_retry.stop();
  m_timer.stop();
  setViewing(false);
  if (m_socket) {
    m_socket->disconnect(this);
    m_socket->abort();
    m_socket->deleteLater();
    m_socket = nullptr;
  }
}

void PreviewSource::connected()
{
  qInfo().noquote() << "screen preview: connected to" << m_host;
  m_socket->write(encode(Msg::Hello, m_name.toUtf8()));
}

void PreviewSource::read()
{
  m_buffer += m_socket->readAll();
  QList<QPair<Msg, QByteArray>> messages;
  if (!decode(m_buffer, messages)) {
    m_socket->abort();
    return;
  }
  for (const auto &message : std::as_const(messages)) {
    if (message.first == Msg::Start) {
      m_lastFrame = {};
      setViewing(true);
      m_timer.start();
      sendFrame();
    } else if (message.first == Msg::Stop) {
      m_timer.stop();
      setViewing(false);
    }
  }
}

void PreviewSource::sendFrame()
{
  // only the newest frame matters: skip while the previous one is still being sent
  if (!m_socket || m_socket->bytesToWrite() > 0)
    return;

  auto screen = QGuiApplication::primaryScreen();
  if (!screen)
    return;

  // shortcut: grab + jpeg encode run on the ui thread at 10 fps, move to a worker if the client gui stutters
  const auto geometry = screen->geometry();
  const auto frame =
      composeFrame(screen->grabWindow(0).toImage(), geometry.size(), QCursor::pos(screen) - geometry.topLeft());
  if (frame.isNull() || frame == m_lastFrame)
    return;
  m_lastFrame = frame;

  QByteArray jpeg;
  QBuffer buffer(&jpeg);
  buffer.open(QIODevice::WriteOnly);
  if (frame.save(&buffer, "JPG", 90))
    m_socket->write(encode(Msg::Frame, jpeg));
}

void PreviewSource::setViewing(bool viewing)
{
  if (m_viewing == viewing)
    return;
  m_viewing = viewing;
  Q_EMIT viewingChanged(viewing);
}

} // namespace deskflow::gui::preview
