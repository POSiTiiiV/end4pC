// The layouts of the multiple wallpapers, for Settings and the wallpaper picker. L: a tile; v500(A,B): A left of B, h500(A,B): A over B, 500 of 1000 to A.
#pragma once
#include <string>
#include <vector>

inline const std::vector<std::string> kCollagePresets = {
    "v500(L,L)", "h500(L,L)", "v620(L,h500(L,L))", "v380(h500(L,L),L)", "h600(L,v500(L,L))",
    "v333(L,v500(L,L))", "v500(h500(L,L),h500(L,L))", "v600(L,h333(L,h500(L,L)))",
    "v500(h500(L,v500(L,L)),h500(v500(L,L),L))", "v333(h500(L,L),v500(h500(L,L),h500(L,L)))",
    "h333(L,h500(L,L))", "v250(L,v667(L,L))", "h620(v500(L,L),L)", "v300(h333(L,h500(L,L)),L)",
    "h700(L,v333(L,v500(L,L)))", "v700(h500(L,L),h250(L,h333(L,h500(L,L))))",
    "h500(v333(L,v500(L,L)),v500(L,L))", "v500(L,h500(v500(L,L),v500(L,L)))",
    "v500(L,h500(v500(L,L),v333(L,v500(L,L))))", "v500(L,h500(L,v500(L,L)))", "h300(L,v500(L,L))",
    "v500(L,h700(L,L))", "v500(h350(L,L),L)", "v350(L,h333(L,h500(L,L)))", "v500(v500(L,L),v500(L,L))",
    "h500(h500(L,L),h500(L,L))", "v250(h500(L,L),v667(L,h500(L,L)))", "h550(L,h500(v500(L,L),v500(L,L)))",
    "v600(h600(L,v500(L,L)),h333(L,h500(L,L)))", "v500(h333(L,h500(L,L)),h500(L,L))",
};
