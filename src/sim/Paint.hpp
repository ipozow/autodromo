#pragma once
#include <array>

namespace autodromo {
// Stable garage IDs. The first entries keep liveries saved before the
// introduction of independent wheel, caliper and trim colours.
struct Swatch {
    const char* name;
    unsigned rgb;
};
inline constexpr std::array paints{
    Swatch{"De fábrica",0}, Swatch{"Carmín",0xd0162b}, Swatch{"Azul Egeo",0x0663c1},
    Swatch{"Jade",0x029477}, Swatch{"Naranja",0xff611c}, Swatch{"Perla",0xdde4ed},
    Swatch{"Grafito",0x292f38}, Swatch{"Oro",0xd6a148}, Swatch{"Violeta",0x7521aa},
    Swatch{"Cobre",0xb25432}, Swatch{"Hielo",0x8acded}, Swatch{"Lima",0xbdd825},
    Swatch{"Arena",0xd3bd98}, Swatch{"Plata",0x9da7b1}, Swatch{"Magenta",0xdf1967},
    Swatch{"Bosque",0x103934}
};
inline constexpr std::array decals{"Liso","Doble banda","Diagonal","Herencia","Competición",
                                  "Ráfaga","Damero","Horizonte"};
inline constexpr std::array paintFinishes{"Brillo","Satinado","Mate","Metalizado","Tornasol"};
inline constexpr std::array badges{"Automático","Visible","Oculto"};
struct Livery {
    unsigned color{},design{},number{7},finish{},accent{},rims{},calipers{},badge{};
    bool operator==(const Livery&) const = default;
    bool valid() const {
        return color<paints.size() && design<decals.size() && number>=1 && number<=99 &&
            finish<paintFinishes.size() && accent<paints.size() && rims<paints.size() &&
            calipers<paints.size() && badge<badges.size();
    }
    bool hasNumber(unsigned sponsor) const {
        return sponsor || badge==1 || (badge==0 && (number!=7 || design));
    }
};
}
