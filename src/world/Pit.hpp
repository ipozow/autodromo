#pragma once
#include "Mesh.hpp"

namespace autodromo::pit {
// The same service pose is mirrored at the four corners. The upper
// vertices of the suit follow the shoulder girdle. Gloves and tools
// have their own rigid transforms after solving both elbow positions.
enum Bone : unsigned {
    floor,body,head,armLeft,armRight,sleeveLeft,sleeveRight,gloveLeft,gloveRight,
    wrench,socket,spare,jack,signal,count
};
constexpr V3 belt{2.012f,.48f,0},chin{1.815f,.983f,0};
constexpr V3 shoulder(float side) {return {1.85f,.89f,side*.185f};}
constexpr float upperLength=.351f,foreLength=.325f;
constexpr unsigned stride=32;
Mesh buildBox();
}
