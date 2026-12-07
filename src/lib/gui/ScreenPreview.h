/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QHash>
#include <QImage>
#include <QPointer>
#include <QTimer>
#include <QWidget>

class QSslSocket;
class QTcpServer;
class QTcpSocket;

namespace deskflow::gui::preview {

// Wire format: [quint32 length][quint8 type][payload], length counts type + payload.
enum class Msg : quint8
{
  Hello = 'H', // source -> viewer, payload: utf8 screen name
  Frame = 'F', // source -> viewer, payload: jpeg
  Start = 'S', // viewer -> source
  Stop = 'P'   // viewer -> source
};

inline constexpr int kMaxMessage = 8 * 1024 * 1024;
inline constexpr QSize kFrameSize{2560, 1440};
inline constexpr int kFrameIntervalMs = 100;

QByteArray encode(Msg type, const QByteArray &payload = {});

/**
 * @brief Pops complete messages from buffer. Returns false when the stream is invalid.
 */
bool decode(QByteArray &buffer, QList<QPair<Msg, QByteArray>> &out);

/**
 * @brief Shrink a screen grab to fit kFrameSize (never upscale) and draw the cursor at cursorPos (logical,
 * screen-relative).
 */
QImage composeFrame(const QImage &grab, const QSize &logicalSize, const QPoint &cursorPos);

/**
 * @brief Port used for preview, next to the core port.
 */
quint16 port();

/**
 * @brief Read-only window that shows the screen of one client.
 */
class PreviewWindow : public QWidget
{
  Q_OBJECT
public:
  explicit PreviewWindow(const QString &name);
  void setFrame(const QImage &frame);
  void setStatus(const QString &status);

Q_SIGNALS:
  void closed();

protected:
  void paintEvent(QPaintEvent *) override;
  void closeEvent(QCloseEvent *e) override;

private:
  QImage m_frame;
  QString m_status;
};

/**
 * @brief Server side: accepts sources from connected clients and owns the preview windows.
 */
class PreviewViewer : public QObject
{
  Q_OBJECT
public:
  explicit PreviewViewer(QObject *parent = nullptr);
  void start();
  void stop();
  void setConnectedClients(const QStringList &clients);
  QStringList sharingClients() const;
  void view(const QString &name);

Q_SIGNALS:
  void sharingClientsChanged();

private:
  void accept(QTcpSocket *socket);
  void read(QTcpSocket *socket);
  void dropSource(const QString &name, const QString &status);

  QTcpServer *m_server = nullptr;
  QStringList m_connectedClients;
  QHash<QString, QPointer<QTcpSocket>> m_sources;
  QHash<QString, QPointer<PreviewWindow>> m_windows;
};

/**
 * @brief Client side: connects to the server and streams the primary screen while a viewer is open.
 */
class PreviewSource : public QObject
{
  Q_OBJECT
public:
  explicit PreviewSource(QObject *parent = nullptr);
  void start(const QString &host, const QString &name);
  void stop();

Q_SIGNALS:
  void viewingChanged(bool viewing);

private:
  void connected();
  void read();
  void sendFrame();
  void setViewing(bool viewing);

  QSslSocket *m_socket = nullptr;
  QTimer m_timer;
  QTimer m_retry;
  QString m_host;
  QString m_name;
  QString m_lastError;
  QByteArray m_buffer;
  QImage m_lastFrame;
  bool m_viewing = false;
};

} // namespace deskflow::gui::preview
