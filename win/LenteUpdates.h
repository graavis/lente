// Lente for Windows: the "a newer version is out" notice. The same rules as on the Mac: looks at the version number on GitHub at most
// once a day and only when a window opens, sends nothing about the user or the song, and stays silent when there is no connection.
#pragma once
#include <string>

namespace lente::updates {
std::string newer(); // the version to tell about, or nothing
void look();         // asks GitHub in the background, if a day has passed
void skip();
bool on();
void setOn(bool on);
void openDownload();
} // namespace lente::updates
