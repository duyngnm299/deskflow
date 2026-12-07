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

#include <memory>

class QFile;
class QMimeData;
class QSaveFile;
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
  Stop = 'P',  // viewer -> source
  // file transfer, either direction, one file at a time
  FileBegin = 'B', // payload: quint64 size (big endian) + utf8 file name
  FileData = 'D',  // payload: next chunk
  FileEnd = 'E',
  FileAck = 'A',   // receiver -> sender, payload: utf8 saved file name
  FileReject = 'R' // receiver -> sender, payload: utf8 reason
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
 * @brief Turn a peer-supplied file name into a safe base name for any OS.
 */
QString safeFileName(const QString &name);

/**
 * @brief Regular local files carried by a drag, folders and remote items are skipped.
 */
QStringList localFiles(const QMimeData *mime);

/**
 * @brief First free "name", "name (1).ext", "name (2).ext"... in dir.
 */
QString uniquePath(const QString &dir, const QString &name);

/**
 * @brief Copies files over a preview connection into the peer's Downloads folder.
 */
class FileChannel : public QObject
{
  Q_OBJECT
public:
  FileChannel(QTcpSocket *socket, bool canReceive, const QString &downloadDir, QObject *parent = nullptr);
  ~FileChannel() override;
  void send(const QStringList &paths);
  /**
   * @brief Handles file messages, returns false for any other message type.
   */
  bool handle(Msg type, const QByteArray &payload);

Q_SIGNALS:
  void received(const QString &path);
  void sent(const QString &name);
  void failed(const QString &message);

private:
  void pump();
  void reject(const QString &reason);

  QTcpSocket *m_socket;
  bool m_canReceive;
  QString m_downloadDir;
  QStringList m_queue;
  std::unique_ptr<QFile> m_sending;
  QStringList m_awaitingAck;
  std::unique_ptr<QSaveFile> m_receiving;
  bool m_skipping = false;
  quint64 m_expected = 0;
  quint64 m_got = 0;
};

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
  void filesDropped(const QStringList &paths);

protected:
  void dragEnterEvent(QDragEnterEvent *e) override;
  void dragLeaveEvent(QDragLeaveEvent *) override;
  void dropEvent(QDropEvent *e) override;
  void paintEvent(QPaintEvent *) override;
  void closeEvent(QCloseEvent *e) override;

private:
  QString m_name;
  QImage m_frame;
  QString m_status;
  bool m_dropping = false;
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
  void sendFiles(const QString &name, const QStringList &paths);

Q_SIGNALS:
  void sharingClientsChanged();
  void fileReceived(const QString &from, const QString &path);
  void fileSent(const QString &to, const QString &name);
  void fileFailed(const QString &peer, const QString &message);

private:
  void accept(QTcpSocket *socket);
  void read(QTcpSocket *socket);
  void dropSource(const QString &name, const QString &status);

  QTcpServer *m_server = nullptr;
  QStringList m_connectedClients;
  QHash<QString, QPointer<QTcpSocket>> m_sources;
  QHash<QString, QPointer<PreviewWindow>> m_windows;
  QHash<QString, QPointer<FileChannel>> m_files;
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
  void sendFiles(const QStringList &paths);
  bool isReady() const
  {
    return m_ready;
  }

Q_SIGNALS:
  void viewingChanged(bool viewing);
  void readyChanged(bool ready);
  void fileReceived(const QString &path);
  void fileSent(const QString &name);
  void fileFailed(const QString &message);

private:
  void connected(bool trusted);
  void setReady(bool ready);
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
  bool m_ready = false;
  QPointer<FileChannel> m_files;
};

} // namespace deskflow::gui::preview
