/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ScreenPreviewTests.h"

#include "gui/ScreenPreview.h"

#include "common/Settings.h"
#include "gui/TlsUtility.h"
#include "net/FingerprintDatabase.h"

#include <QApplication>
#include <QDir>
#include <QSignalSpy>
#include <QtEndian>

using namespace deskflow::gui::preview;

void ScreenPreviewTests::initTestCase()
{
  QDir().mkpath(QStringLiteral("tmp/preview"));
  QFile::remove(QStringLiteral("tmp/preview/Deskflow.conf"));
  Settings::setSettingsFile(QStringLiteral("tmp/preview/Deskflow.conf"));
  Settings::setStateFile(QStringLiteral("tmp/preview/Deskflow.state"));
  Settings::setValue(Settings::Security::TlsEnabled, false);
  Settings::setValue(Settings::Core::Port, 34800);
}

void ScreenPreviewTests::decodeSplitMessages()
{
  const auto stream = encode(Msg::Hello, "pc") + encode(Msg::Start) + encode(Msg::Frame, "jpg");
  QByteArray buffer = stream.left(7);
  QList<QPair<Msg, QByteArray>> out;

  QVERIFY(decode(buffer, out));
  QCOMPARE(out.size(), 1);
  QCOMPARE(out[0].first, Msg::Hello);
  QCOMPARE(out[0].second, QByteArray("pc"));

  buffer += stream.mid(7);
  QVERIFY(decode(buffer, out));
  QCOMPARE(out.size(), 3);
  QCOMPARE(out[1].first, Msg::Start);
  QCOMPARE(out[2].second, QByteArray("jpg"));
  QVERIFY(buffer.isEmpty());
}

void ScreenPreviewTests::decodeRejectsOversize()
{
  QByteArray buffer(4, Qt::Uninitialized);
  qToBigEndian<quint32>(kMaxMessage + 1, buffer.data());
  QList<QPair<Msg, QByteArray>> out;
  QVERIFY(!decode(buffer, out));
}

void ScreenPreviewTests::composeFrameScalesAndDrawsCursor()
{
  // 2x HiDPI grab of a 1920x1080 logical screen is shrunk to kFrameSize
  QImage grab(3840, 2160, QImage::Format_RGB32);
  grab.fill(Qt::black);

  const auto frame = composeFrame(grab, {1920, 1080}, {960, 540});
  QCOMPARE(frame.size(), kFrameSize);
  // cursor tip maps to the centre of the frame
  QCOMPARE(QColor(frame.pixel(1282, 730)), QColor(Qt::white));

  // Windows at 150%: 1280x720 logical, 1920x1080 physical keeps its physical pixels
  QImage scaled(1920, 1080, QImage::Format_RGB32);
  scaled.fill(Qt::black);
  QCOMPARE(composeFrame(scaled, {1280, 720}, {0, 0}).size(), QSize(1920, 1080));
  QCOMPARE(QColor(frame.pixel(100, 100)), QColor(Qt::black));
}

void ScreenPreviewTests::loopbackStartStop()
{
  PreviewViewer viewer;
  PreviewSource source;
  QSignalSpy sharing(&viewer, &PreviewViewer::sharingClientsChanged);
  QSignalSpy viewing(&source, &PreviewSource::viewingChanged);

  viewer.start();
  viewer.setConnectedClients({QStringLiteral("pc")});
  source.start(QStringLiteral("127.0.0.1"), QStringLiteral("pc"));
  QVERIFY(sharing.wait());
  QCOMPARE(viewer.sharingClients(), QStringList{QStringLiteral("pc")});

  viewer.view(QStringLiteral("pc"));
  QVERIFY(viewing.wait());
  QCOMPARE(viewing.last().at(0).toBool(), true);

  auto window = qobject_cast<PreviewWindow *>(QApplication::topLevelWidgets().constFirst());
  QVERIFY(window);
  window->close();
  QVERIFY(viewing.wait());
  QCOMPARE(viewing.last().at(0).toBool(), false);

  // client leaves the deskflow session: its preview source is dropped
  viewer.setConnectedClients({});
  QVERIFY(viewer.sharingClients().isEmpty());
  source.stop();
  viewer.stop();
}

void ScreenPreviewTests::rejectsUnknownComputer()
{
  PreviewViewer viewer;
  PreviewSource source;
  QSignalSpy sharing(&viewer, &PreviewViewer::sharingClientsChanged);

  viewer.start();
  viewer.setConnectedClients({QStringLiteral("pc")});
  source.start(QStringLiteral("127.0.0.1"), QStringLiteral("intruder"));
  QVERIFY(!sharing.wait(1000));
  QVERIFY(viewer.sharingClients().isEmpty());
  source.stop();
  viewer.stop();
}

void ScreenPreviewTests::tlsRequiresTrustedServer()
{
#ifdef Q_OS_WIN
  QSKIP("trusted db lives in ProgramData on Windows, cannot isolate it in a test");
#endif
  const auto certPath = QDir::current().absoluteFilePath(QStringLiteral("tmp/preview/tls/test.pem"));
  QFile::remove(certPath);
  Settings::setValue(Settings::Security::Certificate, certPath);
  Settings::setValue(Settings::Security::TlsEnabled, true);
  QVERIFY(deskflow::gui::TlsUtility::generateCertificate());
  const auto dbPath = Settings::tlsTrustedServersDb();
  QVERIFY2(dbPath.contains(QStringLiteral("tmp/preview")), qPrintable(dbPath)); // never touch the real db
  QFile::remove(dbPath);

  PreviewViewer viewer;
  PreviewSource source;
  QSignalSpy sharing(&viewer, &PreviewViewer::sharingClientsChanged);
  viewer.start();
  viewer.setConnectedClients({QStringLiteral("pc")});

  // untrusted server: the source must not say hello
  source.start(QStringLiteral("127.0.0.1"), QStringLiteral("pc"));
  QVERIFY(!sharing.wait(1500));
  source.stop();

  FingerprintDatabase db;
  db.addTrusted({QCryptographicHash::Sha256, deskflow::gui::TlsUtility::certFingerprint(certPath)});
  QVERIFY(db.write(dbPath));
  source.start(QStringLiteral("127.0.0.1"), QStringLiteral("pc"));
  QVERIFY(sharing.wait());
  QCOMPARE(viewer.sharingClients(), QStringList{QStringLiteral("pc")});

  source.stop();
  viewer.stop();
  Settings::setValue(Settings::Security::TlsEnabled, false);
}

QTEST_MAIN(ScreenPreviewTests)
