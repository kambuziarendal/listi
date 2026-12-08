// SPDX-License-Identifier: MIT
#pragma once
#include <Messenger.h>
#include <Message.h>
class BView;
class BWindow;
namespace Listi { struct ServerLink; }
BView *CreateConnectionView(BMessenger pane, BMessenger closeTarget,
                            const BMessage &closeMessage, const Listi::ServerLink *link = nullptr);

void ShowServerConnection(BWindow *owner, BMessenger pane, const Listi::ServerLink &link);
