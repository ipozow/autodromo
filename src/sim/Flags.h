#pragma once
// Station offsets in metres. The marshals, AI and stewards must agree at
// the timing line as well as everywhere else on the lap.
#ifndef __METAL_VERSION__
namespace autodromo {
#endif
enum FlagDistance : int { CautionBefore=270, CautionAfter=40, ClearAfter=CautionAfter+185 };
inline bool cautionZone(float ahead) {return ahead>=-CautionAfter && ahead<=CautionBefore;}
inline bool greenZone(float ahead) {return ahead<-CautionAfter && ahead>=-ClearAfter;}
#ifndef __METAL_VERSION__
}
#endif
