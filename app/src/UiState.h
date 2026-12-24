#pragma once

#include <QString>

// Small on/off choices about the chrome that are kept between runs as soon as
// they are made: the banner folded to its strip, How-To following clicks
// (JAN-1005). Not a workspace (`Workspace.h`) — that is written when one is
// saved, and these are written the moment they change, the way PAGEdesigner
// keeps the same two.
//
// AppConfigLocation/ui-state.json, or `$GRAPHICARTIST_CONFIG_DIR/ui-state.json`
// when that is set — the override Prefs::path() and Session::path() take, so a
// test never writes into the real one.
namespace UiState {

QString path();
bool flag(const QString &key, bool fallback);
void setFlag(const QString &key, bool on);

} // namespace UiState
