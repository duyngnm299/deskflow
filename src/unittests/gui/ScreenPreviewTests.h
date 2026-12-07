/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include <QTest>

class ScreenPreviewTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void initTestCase();
  void decodeSplitMessages();
  void decodeRejectsOversize();
  void composeFrameScalesAndDrawsCursor();
  void loopbackStartStop();
  void rejectsUnknownComputer();
  void tlsRequiresTrustedServer();
  void safeFileNames();
  void fileTransfer();
};
