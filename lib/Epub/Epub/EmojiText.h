#pragma once

#include <cstddef>
#include <cstdint>

// Typed stand-ins for emojis and symbols that the reading font cannot draw, so a
// chat scene shows ":)" instead of a replacement box. Plain ASCII: every font has it.
namespace emojiText {

inline bool isEmojiBlock(const uint32_t cp) { return cp >= 0x1F000 && cp <= 0x1FAFF; }

inline bool isRegional(const uint32_t cp) { return cp >= 0x1F1E6 && cp <= 0x1F1FF; }

// Skin tones, variation selectors, keycaps and tag characters only change the emoji before them.
inline bool isModifier(const uint32_t cp) {
  return (cp >= 0x1F3FB && cp <= 0x1F3FF) || cp == 0xFE0E || cp == 0xFE0F || cp == 0x20E3 ||
         (cp >= 0xE0020 && cp <= 0xE007F);
}

// The text for cp, or nullptr when it is an ordinary character to leave alone.
inline const char* textFor(const uint32_t cp) {
  if (cp < 0x2190) return nullptr;
  switch (cp) {
    // Symbols
    case 0x2190: return "<-";
    case 0x2192: return "->";
    case 0x2194: return "<->";
    case 0x2639: case 0x1F641: case 0x1F614: case 0x1F61E: case 0x1F61F: case 0x1F615: case 0x1F625: case 0x1F613:
      return ":(";
    case 0x263A: case 0x263B: case 0x1F642: case 0x1F60A: case 0x1F60C: case 0x1F917: case 0x1F972: return ":)";
    case 0x2661: case 0x2665: case 0x2763: case 0x2764: case 0x1F90D: case 0x1F90E: case 0x1F9E1: case 0x1F5A4:
    case 0x1FA75: case 0x1FA76: case 0x1FA77: case 0x1F48C: case 0x1F970: return "<3";
    case 0x1F494: return "</3";
    case 0x2605: case 0x2606: case 0x2728: case 0x2729: case 0x2B50: case 0x25CA: case 0x25C6: case 0x25C7:
      return "*";
    case 0x2620: return "x_x";
    case 0x2669: case 0x266A: case 0x266B: case 0x266C: return "~";
    case 0x2716: case 0x2717: case 0x274C: return "x";
    case 0x2753: case 0x2754: return "?";
    case 0x2755: case 0x2757: case 0x203C: return "!";
    case 0x2610: return "[ ]";
    case 0x2611: case 0x2705: return "[v]";
    case 0x2612: return "[x]";
    case 0x270E: case 0x270F: case 0x2710: return "*";
    case 0x1F440: return "o_o";
    case 0x1FAF6: return "<3";
    // Faces
    case 0x1F600: case 0x1F601: case 0x1F603: case 0x1F604: case 0x1F638: case 0x1F63A: case 0x1F929: return ":D";
    case 0x1F602: case 0x1F605: case 0x1F606: case 0x1F923: case 0x1F639: return "xD";
    case 0x1F607: return "O:)";
    case 0x1F608: case 0x1F47F: return ">:)";
    case 0x1F609: return ";)";
    case 0x1F60B: case 0x1F61B: case 0x1F61D: case 0x1F924: return ":P";
    case 0x1F61C: case 0x1F92A: return ";P";
    case 0x1F60D: case 0x1F63B: return "*_*";
    case 0x1F60E: return "B)";
    case 0x1F60F: case 0x1F63C: return ";]";
    case 0x1F610: case 0x1F611: case 0x1F636: case 0x1FAE5: return ":|";
    case 0x1F612: case 0x1F644: case 0x1F62A: case 0x1F926: return "-_-";
    case 0x1F616: case 0x1F623: case 0x1F629: case 0x1F62B: return ">_<";
    case 0x1F617: case 0x1F618: case 0x1F619: case 0x1F61A: case 0x1F63D: case 0x1F48B: return ":*";
    case 0x1F620: case 0x1F621: case 0x1F624: case 0x1F92C: case 0x1F63E: return ">:(";
    case 0x1F622: case 0x1F63F: return ":'(";
    case 0x1F62D: case 0x1F97A: case 0x1F979: return "T_T";
    case 0x1F626: case 0x1F627: case 0x1F628: case 0x1F62E: case 0x1F62F: case 0x1F630: case 0x1F631: case 0x1F632:
    case 0x1F633: case 0x1F640: case 0x1F92F: case 0x1F92D: return ":O";
    case 0x1F62C: case 0x1FAE0: return ":/";
    case 0x1F634: case 0x1F4A4: return "zZz";
    case 0x1F635: case 0x1F480: case 0x1F922: case 0x1F92E: return "x_x";
    case 0x1F643: return "(:";
    case 0x1F914: case 0x1F928: return ":/";
    case 0x1F910: return ":X";
    // Hands
    case 0x1F44D: case 0x1F44C: return "(y)";
    case 0x1F44E: return "(n)";
    case 0x1F44B: return "o/";
    case 0x1F64C: case 0x1F389: case 0x1F38A: return "\\o/";
    case 0x1F937: return "-\\_(:/)_/-";
    default: break;
  }
  if (cp >= 0x1F493 && cp <= 0x1F49F) return "<3";  // every coloured and beating heart
  // Anything else pictured: a small star rather than a box.
  return isEmojiBlock(cp) ? "*" : nullptr;
}

}  // namespace emojiText
