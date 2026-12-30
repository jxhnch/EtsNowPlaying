#pragma once

#include <string>
#include <vector>

namespace ep {

// The folder given with the game's `-homedir` launch option, or "" when there is none. `args` is the command line split
// by CommandLineToArgvW; args[0] is the executable. The game then keeps its own folder (profiles, live_streams.sii,
// game.log.txt, ...) in <home>\<game name> instead of Documents\<game name>.
std::wstring HomeDirFromArgs(const std::vector<std::wstring>& args);

}  // namespace ep
