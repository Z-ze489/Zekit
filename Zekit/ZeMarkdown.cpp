#include "include/ZeMarkdown.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <cctype>
#include <list>
#include <memory>
#include <map>
#include <string>
#include <vector>

namespace Kit {

namespace {

struct ZeEntity {
    const char* name;
    const char* utf8;
};

static const ZeEntity kZeEntities[] = {
    {"AElig", "\xc3\x86"}, {"AMP", "\x26"}, {"Aacute", "\xc3\x81"}, {"Abreve", "\xc4\x82"},
    {"Acirc", "\xc3\x82"}, {"Acy", "\xd0\x90"}, {"Afr", "\xf0\x9d\x94\x84"}, {"Agrave", "\xc3\x80"},
    {"Alpha", "\xce\x91"}, {"Amacr", "\xc4\x80"}, {"And", "\xe2\xa9\x93"}, {"Aogon", "\xc4\x84"},
    {"Aopf", "\xf0\x9d\x94\xb8"}, {"ApplyFunction", "\xe2\x81\xa1"}, {"Aring", "\xc3\x85"}, {"Ascr", "\xf0\x9d\x92\x9c"},
    {"Assign", "\xe2\x89\x94"}, {"Atilde", "\xc3\x83"}, {"Auml", "\xc3\x84"}, {"Backslash", "\xe2\x88\x96"},
    {"Barv", "\xe2\xab\xa7"}, {"Barwed", "\xe2\x8c\x86"}, {"Bcy", "\xd0\x91"}, {"Because", "\xe2\x88\xb5"},
    {"Bernoullis", "\xe2\x84\xac"}, {"Beta", "\xce\x92"}, {"Bfr", "\xf0\x9d\x94\x85"}, {"Bopf", "\xf0\x9d\x94\xb9"},
    {"Breve", "\xcb\x98"}, {"Bscr", "\xe2\x84\xac"}, {"Bumpeq", "\xe2\x89\x8e"}, {"CHcy", "\xd0\xa7"},
    {"COPY", "\xc2\xa9"}, {"Cacute", "\xc4\x86"}, {"Cap", "\xe2\x8b\x92"}, {"CapitalDifferentialD", "\xe2\x85\x85"},
    {"Cayleys", "\xe2\x84\xad"}, {"Ccaron", "\xc4\x8c"}, {"Ccedil", "\xc3\x87"}, {"Ccirc", "\xc4\x88"},
    {"Cconint", "\xe2\x88\xb0"}, {"Cdot", "\xc4\x8a"}, {"Cedilla", "\xc2\xb8"}, {"CenterDot", "\xc2\xb7"},
    {"Cfr", "\xe2\x84\xad"}, {"Chi", "\xce\xa7"}, {"CircleDot", "\xe2\x8a\x99"}, {"CircleMinus", "\xe2\x8a\x96"},
    {"CirclePlus", "\xe2\x8a\x95"}, {"CircleTimes", "\xe2\x8a\x97"}, {"ClockwiseContourIntegral", "\xe2\x88\xb2"}, {"CloseCurlyDoubleQuote", "\xe2\x80\x9d"},
    {"CloseCurlyQuote", "\xe2\x80\x99"}, {"Colon", "\xe2\x88\xb7"}, {"Colone", "\xe2\xa9\xb4"}, {"Congruent", "\xe2\x89\xa1"},
    {"Conint", "\xe2\x88\xaf"}, {"ContourIntegral", "\xe2\x88\xae"}, {"Copf", "\xe2\x84\x82"}, {"Coproduct", "\xe2\x88\x90"},
    {"CounterClockwiseContourIntegral", "\xe2\x88\xb3"}, {"Cross", "\xe2\xa8\xaf"}, {"Cscr", "\xf0\x9d\x92\x9e"}, {"Cup", "\xe2\x8b\x93"},
    {"CupCap", "\xe2\x89\x8d"}, {"DD", "\xe2\x85\x85"}, {"DDotrahd", "\xe2\xa4\x91"}, {"DJcy", "\xd0\x82"},
    {"DScy", "\xd0\x85"}, {"DZcy", "\xd0\x8f"}, {"Dagger", "\xe2\x80\xa1"}, {"Darr", "\xe2\x86\xa1"},
    {"Dashv", "\xe2\xab\xa4"}, {"Dcaron", "\xc4\x8e"}, {"Dcy", "\xd0\x94"}, {"Del", "\xe2\x88\x87"},
    {"Delta", "\xce\x94"}, {"Dfr", "\xf0\x9d\x94\x87"}, {"DiacriticalAcute", "\xc2\xb4"}, {"DiacriticalDot", "\xcb\x99"},
    {"DiacriticalDoubleAcute", "\xcb\x9d"}, {"DiacriticalGrave", "\x60"}, {"DiacriticalTilde", "\xcb\x9c"}, {"Diamond", "\xe2\x8b\x84"},
    {"DifferentialD", "\xe2\x85\x86"}, {"Dopf", "\xf0\x9d\x94\xbb"}, {"Dot", "\xc2\xa8"}, {"DotDot", "\xe2\x83\x9c"},
    {"DotEqual", "\xe2\x89\x90"}, {"DoubleContourIntegral", "\xe2\x88\xaf"}, {"DoubleDot", "\xc2\xa8"}, {"DoubleDownArrow", "\xe2\x87\x93"},
    {"DoubleLeftArrow", "\xe2\x87\x90"}, {"DoubleLeftRightArrow", "\xe2\x87\x94"}, {"DoubleLeftTee", "\xe2\xab\xa4"}, {"DoubleLongLeftArrow", "\xe2\x9f\xb8"},
    {"DoubleLongLeftRightArrow", "\xe2\x9f\xba"}, {"DoubleLongRightArrow", "\xe2\x9f\xb9"}, {"DoubleRightArrow", "\xe2\x87\x92"}, {"DoubleRightTee", "\xe2\x8a\xa8"},
    {"DoubleUpArrow", "\xe2\x87\x91"}, {"DoubleUpDownArrow", "\xe2\x87\x95"}, {"DoubleVerticalBar", "\xe2\x88\xa5"}, {"DownArrow", "\xe2\x86\x93"},
    {"DownArrowBar", "\xe2\xa4\x93"}, {"DownArrowUpArrow", "\xe2\x87\xb5"}, {"DownBreve", "\xcc\x91"}, {"DownLeftRightVector", "\xe2\xa5\x90"},
    {"DownLeftTeeVector", "\xe2\xa5\x9e"}, {"DownLeftVector", "\xe2\x86\xbd"}, {"DownLeftVectorBar", "\xe2\xa5\x96"}, {"DownRightTeeVector", "\xe2\xa5\x9f"},
    {"DownRightVector", "\xe2\x87\x81"}, {"DownRightVectorBar", "\xe2\xa5\x97"}, {"DownTee", "\xe2\x8a\xa4"}, {"DownTeeArrow", "\xe2\x86\xa7"},
    {"Downarrow", "\xe2\x87\x93"}, {"Dscr", "\xf0\x9d\x92\x9f"}, {"Dstrok", "\xc4\x90"}, {"ENG", "\xc5\x8a"},
    {"ETH", "\xc3\x90"}, {"Eacute", "\xc3\x89"}, {"Ecaron", "\xc4\x9a"}, {"Ecirc", "\xc3\x8a"},
    {"Ecy", "\xd0\xad"}, {"Edot", "\xc4\x96"}, {"Efr", "\xf0\x9d\x94\x88"}, {"Egrave", "\xc3\x88"},
    {"Element", "\xe2\x88\x88"}, {"Emacr", "\xc4\x92"}, {"EmptySmallSquare", "\xe2\x97\xbb"}, {"EmptyVerySmallSquare", "\xe2\x96\xab"},
    {"Eogon", "\xc4\x98"}, {"Eopf", "\xf0\x9d\x94\xbc"}, {"Epsilon", "\xce\x95"}, {"Equal", "\xe2\xa9\xb5"},
    {"EqualTilde", "\xe2\x89\x82"}, {"Equilibrium", "\xe2\x87\x8c"}, {"Escr", "\xe2\x84\xb0"}, {"Esim", "\xe2\xa9\xb3"},
    {"Eta", "\xce\x97"}, {"Euml", "\xc3\x8b"}, {"Exists", "\xe2\x88\x83"}, {"ExponentialE", "\xe2\x85\x87"},
    {"Fcy", "\xd0\xa4"}, {"Ffr", "\xf0\x9d\x94\x89"}, {"FilledSmallSquare", "\xe2\x97\xbc"}, {"FilledVerySmallSquare", "\xe2\x96\xaa"},
    {"Fopf", "\xf0\x9d\x94\xbd"}, {"ForAll", "\xe2\x88\x80"}, {"Fouriertrf", "\xe2\x84\xb1"}, {"Fscr", "\xe2\x84\xb1"},
    {"GJcy", "\xd0\x83"}, {"GT", "\x3e"}, {"Gamma", "\xce\x93"}, {"Gammad", "\xcf\x9c"},
    {"Gbreve", "\xc4\x9e"}, {"Gcedil", "\xc4\xa2"}, {"Gcirc", "\xc4\x9c"}, {"Gcy", "\xd0\x93"},
    {"Gdot", "\xc4\xa0"}, {"Gfr", "\xf0\x9d\x94\x8a"}, {"Gg", "\xe2\x8b\x99"}, {"Gopf", "\xf0\x9d\x94\xbe"},
    {"GreaterEqual", "\xe2\x89\xa5"}, {"GreaterEqualLess", "\xe2\x8b\x9b"}, {"GreaterFullEqual", "\xe2\x89\xa7"}, {"GreaterGreater", "\xe2\xaa\xa2"},
    {"GreaterLess", "\xe2\x89\xb7"}, {"GreaterSlantEqual", "\xe2\xa9\xbe"}, {"GreaterTilde", "\xe2\x89\xb3"}, {"Gscr", "\xf0\x9d\x92\xa2"},
    {"Gt", "\xe2\x89\xab"}, {"HARDcy", "\xd0\xaa"}, {"Hacek", "\xcb\x87"}, {"Hat", "\x5e"},
    {"Hcirc", "\xc4\xa4"}, {"Hfr", "\xe2\x84\x8c"}, {"HilbertSpace", "\xe2\x84\x8b"}, {"Hopf", "\xe2\x84\x8d"},
    {"HorizontalLine", "\xe2\x94\x80"}, {"Hscr", "\xe2\x84\x8b"}, {"Hstrok", "\xc4\xa6"}, {"HumpDownHump", "\xe2\x89\x8e"},
    {"HumpEqual", "\xe2\x89\x8f"}, {"IEcy", "\xd0\x95"}, {"IJlig", "\xc4\xb2"}, {"IOcy", "\xd0\x81"},
    {"Iacute", "\xc3\x8d"}, {"Icirc", "\xc3\x8e"}, {"Icy", "\xd0\x98"}, {"Idot", "\xc4\xb0"},
    {"Ifr", "\xe2\x84\x91"}, {"Igrave", "\xc3\x8c"}, {"Im", "\xe2\x84\x91"}, {"Imacr", "\xc4\xaa"},
    {"ImaginaryI", "\xe2\x85\x88"}, {"Implies", "\xe2\x87\x92"}, {"Int", "\xe2\x88\xac"}, {"Integral", "\xe2\x88\xab"},
    {"Intersection", "\xe2\x8b\x82"}, {"InvisibleComma", "\xe2\x81\xa3"}, {"InvisibleTimes", "\xe2\x81\xa2"}, {"Iogon", "\xc4\xae"},
    {"Iopf", "\xf0\x9d\x95\x80"}, {"Iota", "\xce\x99"}, {"Iscr", "\xe2\x84\x90"}, {"Itilde", "\xc4\xa8"},
    {"Iukcy", "\xd0\x86"}, {"Iuml", "\xc3\x8f"}, {"Jcirc", "\xc4\xb4"}, {"Jcy", "\xd0\x99"},
    {"Jfr", "\xf0\x9d\x94\x8d"}, {"Jopf", "\xf0\x9d\x95\x81"}, {"Jscr", "\xf0\x9d\x92\xa5"}, {"Jsercy", "\xd0\x88"},
    {"Jukcy", "\xd0\x84"}, {"KHcy", "\xd0\xa5"}, {"KJcy", "\xd0\x8c"}, {"Kappa", "\xce\x9a"},
    {"Kcedil", "\xc4\xb6"}, {"Kcy", "\xd0\x9a"}, {"Kfr", "\xf0\x9d\x94\x8e"}, {"Kopf", "\xf0\x9d\x95\x82"},
    {"Kscr", "\xf0\x9d\x92\xa6"}, {"LJcy", "\xd0\x89"}, {"LT", "\x3c"}, {"Lacute", "\xc4\xb9"},
    {"Lambda", "\xce\x9b"}, {"Lang", "\xe2\x9f\xaa"}, {"Laplacetrf", "\xe2\x84\x92"}, {"Larr", "\xe2\x86\x9e"},
    {"Lcaron", "\xc4\xbd"}, {"Lcedil", "\xc4\xbb"}, {"Lcy", "\xd0\x9b"}, {"LeftAngleBracket", "\xe2\x9f\xa8"},
    {"LeftArrow", "\xe2\x86\x90"}, {"LeftArrowBar", "\xe2\x87\xa4"}, {"LeftArrowRightArrow", "\xe2\x87\x86"}, {"LeftCeiling", "\xe2\x8c\x88"},
    {"LeftDoubleBracket", "\xe2\x9f\xa6"}, {"LeftDownTeeVector", "\xe2\xa5\xa1"}, {"LeftDownVector", "\xe2\x87\x83"}, {"LeftDownVectorBar", "\xe2\xa5\x99"},
    {"LeftFloor", "\xe2\x8c\x8a"}, {"LeftRightArrow", "\xe2\x86\x94"}, {"LeftRightVector", "\xe2\xa5\x8e"}, {"LeftTee", "\xe2\x8a\xa3"},
    {"LeftTeeArrow", "\xe2\x86\xa4"}, {"LeftTeeVector", "\xe2\xa5\x9a"}, {"LeftTriangle", "\xe2\x8a\xb2"}, {"LeftTriangleBar", "\xe2\xa7\x8f"},
    {"LeftTriangleEqual", "\xe2\x8a\xb4"}, {"LeftUpDownVector", "\xe2\xa5\x91"}, {"LeftUpTeeVector", "\xe2\xa5\xa0"}, {"LeftUpVector", "\xe2\x86\xbf"},
    {"LeftUpVectorBar", "\xe2\xa5\x98"}, {"LeftVector", "\xe2\x86\xbc"}, {"LeftVectorBar", "\xe2\xa5\x92"}, {"Leftarrow", "\xe2\x87\x90"},
    {"Leftrightarrow", "\xe2\x87\x94"}, {"LessEqualGreater", "\xe2\x8b\x9a"}, {"LessFullEqual", "\xe2\x89\xa6"}, {"LessGreater", "\xe2\x89\xb6"},
    {"LessLess", "\xe2\xaa\xa1"}, {"LessSlantEqual", "\xe2\xa9\xbd"}, {"LessTilde", "\xe2\x89\xb2"}, {"Lfr", "\xf0\x9d\x94\x8f"},
    {"Ll", "\xe2\x8b\x98"}, {"Lleftarrow", "\xe2\x87\x9a"}, {"Lmidot", "\xc4\xbf"}, {"LongLeftArrow", "\xe2\x9f\xb5"},
    {"LongLeftRightArrow", "\xe2\x9f\xb7"}, {"LongRightArrow", "\xe2\x9f\xb6"}, {"Longleftarrow", "\xe2\x9f\xb8"}, {"Longleftrightarrow", "\xe2\x9f\xba"},
    {"Longrightarrow", "\xe2\x9f\xb9"}, {"Lopf", "\xf0\x9d\x95\x83"}, {"LowerLeftArrow", "\xe2\x86\x99"}, {"LowerRightArrow", "\xe2\x86\x98"},
    {"Lscr", "\xe2\x84\x92"}, {"Lsh", "\xe2\x86\xb0"}, {"Lstrok", "\xc5\x81"}, {"Lt", "\xe2\x89\xaa"},
    {"Map", "\xe2\xa4\x85"}, {"Mcy", "\xd0\x9c"}, {"MediumSpace", "\xe2\x81\x9f"}, {"Mellintrf", "\xe2\x84\xb3"},
    {"Mfr", "\xf0\x9d\x94\x90"}, {"MinusPlus", "\xe2\x88\x93"}, {"Mopf", "\xf0\x9d\x95\x84"}, {"Mscr", "\xe2\x84\xb3"},
    {"Mu", "\xce\x9c"}, {"NJcy", "\xd0\x8a"}, {"Nacute", "\xc5\x83"}, {"Ncaron", "\xc5\x87"},
    {"Ncedil", "\xc5\x85"}, {"Ncy", "\xd0\x9d"}, {"NegativeMediumSpace", "\xe2\x80\x8b"}, {"NegativeThickSpace", "\xe2\x80\x8b"},
    {"NegativeThinSpace", "\xe2\x80\x8b"}, {"NegativeVeryThinSpace", "\xe2\x80\x8b"}, {"NestedGreaterGreater", "\xe2\x89\xab"}, {"NestedLessLess", "\xe2\x89\xaa"},
    {"NewLine", "\x0a"}, {"Nfr", "\xf0\x9d\x94\x91"}, {"NoBreak", "\xe2\x81\xa0"}, {"NonBreakingSpace", "\xc2\xa0"},
    {"Nopf", "\xe2\x84\x95"}, {"Not", "\xe2\xab\xac"}, {"NotCongruent", "\xe2\x89\xa2"}, {"NotCupCap", "\xe2\x89\xad"},
    {"NotDoubleVerticalBar", "\xe2\x88\xa6"}, {"NotElement", "\xe2\x88\x89"}, {"NotEqual", "\xe2\x89\xa0"}, {"NotEqualTilde", "\xe2\x89\x82\xcc\xb8"},
    {"NotExists", "\xe2\x88\x84"}, {"NotGreater", "\xe2\x89\xaf"}, {"NotGreaterEqual", "\xe2\x89\xb1"}, {"NotGreaterFullEqual", "\xe2\x89\xa7\xcc\xb8"},
    {"NotGreaterGreater", "\xe2\x89\xab\xcc\xb8"}, {"NotGreaterLess", "\xe2\x89\xb9"}, {"NotGreaterSlantEqual", "\xe2\xa9\xbe\xcc\xb8"}, {"NotGreaterTilde", "\xe2\x89\xb5"},
    {"NotHumpDownHump", "\xe2\x89\x8e\xcc\xb8"}, {"NotHumpEqual", "\xe2\x89\x8f\xcc\xb8"}, {"NotLeftTriangle", "\xe2\x8b\xaa"}, {"NotLeftTriangleBar", "\xe2\xa7\x8f\xcc\xb8"},
    {"NotLeftTriangleEqual", "\xe2\x8b\xac"}, {"NotLess", "\xe2\x89\xae"}, {"NotLessEqual", "\xe2\x89\xb0"}, {"NotLessGreater", "\xe2\x89\xb8"},
    {"NotLessLess", "\xe2\x89\xaa\xcc\xb8"}, {"NotLessSlantEqual", "\xe2\xa9\xbd\xcc\xb8"}, {"NotLessTilde", "\xe2\x89\xb4"}, {"NotNestedGreaterGreater", "\xe2\xaa\xa2\xcc\xb8"},
    {"NotNestedLessLess", "\xe2\xaa\xa1\xcc\xb8"}, {"NotPrecedes", "\xe2\x8a\x80"}, {"NotPrecedesEqual", "\xe2\xaa\xaf\xcc\xb8"}, {"NotPrecedesSlantEqual", "\xe2\x8b\xa0"},
    {"NotReverseElement", "\xe2\x88\x8c"}, {"NotRightTriangle", "\xe2\x8b\xab"}, {"NotRightTriangleBar", "\xe2\xa7\x90\xcc\xb8"}, {"NotRightTriangleEqual", "\xe2\x8b\xad"},
    {"NotSquareSubset", "\xe2\x8a\x8f\xcc\xb8"}, {"NotSquareSubsetEqual", "\xe2\x8b\xa2"}, {"NotSquareSuperset", "\xe2\x8a\x90\xcc\xb8"}, {"NotSquareSupersetEqual", "\xe2\x8b\xa3"},
    {"NotSubset", "\xe2\x8a\x82\xe2\x83\x92"}, {"NotSubsetEqual", "\xe2\x8a\x88"}, {"NotSucceeds", "\xe2\x8a\x81"}, {"NotSucceedsEqual", "\xe2\xaa\xb0\xcc\xb8"},
    {"NotSucceedsSlantEqual", "\xe2\x8b\xa1"}, {"NotSucceedsTilde", "\xe2\x89\xbf\xcc\xb8"}, {"NotSuperset", "\xe2\x8a\x83\xe2\x83\x92"}, {"NotSupersetEqual", "\xe2\x8a\x89"},
    {"NotTilde", "\xe2\x89\x81"}, {"NotTildeEqual", "\xe2\x89\x84"}, {"NotTildeFullEqual", "\xe2\x89\x87"}, {"NotTildeTilde", "\xe2\x89\x89"},
    {"NotVerticalBar", "\xe2\x88\xa4"}, {"Nscr", "\xf0\x9d\x92\xa9"}, {"Ntilde", "\xc3\x91"}, {"Nu", "\xce\x9d"},
    {"OElig", "\xc5\x92"}, {"Oacute", "\xc3\x93"}, {"Ocirc", "\xc3\x94"}, {"Ocy", "\xd0\x9e"},
    {"Odblac", "\xc5\x90"}, {"Ofr", "\xf0\x9d\x94\x92"}, {"Ograve", "\xc3\x92"}, {"Omacr", "\xc5\x8c"},
    {"Omega", "\xce\xa9"}, {"Omicron", "\xce\x9f"}, {"Oopf", "\xf0\x9d\x95\x86"}, {"OpenCurlyDoubleQuote", "\xe2\x80\x9c"},
    {"OpenCurlyQuote", "\xe2\x80\x98"}, {"Or", "\xe2\xa9\x94"}, {"Oscr", "\xf0\x9d\x92\xaa"}, {"Oslash", "\xc3\x98"},
    {"Otilde", "\xc3\x95"}, {"Otimes", "\xe2\xa8\xb7"}, {"Ouml", "\xc3\x96"}, {"OverBar", "\xe2\x80\xbe"},
    {"OverBrace", "\xe2\x8f\x9e"}, {"OverBracket", "\xe2\x8e\xb4"}, {"OverParenthesis", "\xe2\x8f\x9c"}, {"PartialD", "\xe2\x88\x82"},
    {"Pcy", "\xd0\x9f"}, {"Pfr", "\xf0\x9d\x94\x93"}, {"Phi", "\xce\xa6"}, {"Pi", "\xce\xa0"},
    {"PlusMinus", "\xc2\xb1"}, {"Poincareplane", "\xe2\x84\x8c"}, {"Popf", "\xe2\x84\x99"}, {"Pr", "\xe2\xaa\xbb"},
    {"Precedes", "\xe2\x89\xba"}, {"PrecedesEqual", "\xe2\xaa\xaf"}, {"PrecedesSlantEqual", "\xe2\x89\xbc"}, {"PrecedesTilde", "\xe2\x89\xbe"},
    {"Prime", "\xe2\x80\xb3"}, {"Product", "\xe2\x88\x8f"}, {"Proportion", "\xe2\x88\xb7"}, {"Proportional", "\xe2\x88\x9d"},
    {"Pscr", "\xf0\x9d\x92\xab"}, {"Psi", "\xce\xa8"}, {"QUOT", "\x22"}, {"Qfr", "\xf0\x9d\x94\x94"},
    {"Qopf", "\xe2\x84\x9a"}, {"Qscr", "\xf0\x9d\x92\xac"}, {"RBarr", "\xe2\xa4\x90"}, {"REG", "\xc2\xae"},
    {"Racute", "\xc5\x94"}, {"Rang", "\xe2\x9f\xab"}, {"Rarr", "\xe2\x86\xa0"}, {"Rarrtl", "\xe2\xa4\x96"},
    {"Rcaron", "\xc5\x98"}, {"Rcedil", "\xc5\x96"}, {"Rcy", "\xd0\xa0"}, {"Re", "\xe2\x84\x9c"},
    {"ReverseElement", "\xe2\x88\x8b"}, {"ReverseEquilibrium", "\xe2\x87\x8b"}, {"ReverseUpEquilibrium", "\xe2\xa5\xaf"}, {"Rfr", "\xe2\x84\x9c"},
    {"Rho", "\xce\xa1"}, {"RightAngleBracket", "\xe2\x9f\xa9"}, {"RightArrow", "\xe2\x86\x92"}, {"RightArrowBar", "\xe2\x87\xa5"},
    {"RightArrowLeftArrow", "\xe2\x87\x84"}, {"RightCeiling", "\xe2\x8c\x89"}, {"RightDoubleBracket", "\xe2\x9f\xa7"}, {"RightDownTeeVector", "\xe2\xa5\x9d"},
    {"RightDownVector", "\xe2\x87\x82"}, {"RightDownVectorBar", "\xe2\xa5\x95"}, {"RightFloor", "\xe2\x8c\x8b"}, {"RightTee", "\xe2\x8a\xa2"},
    {"RightTeeArrow", "\xe2\x86\xa6"}, {"RightTeeVector", "\xe2\xa5\x9b"}, {"RightTriangle", "\xe2\x8a\xb3"}, {"RightTriangleBar", "\xe2\xa7\x90"},
    {"RightTriangleEqual", "\xe2\x8a\xb5"}, {"RightUpDownVector", "\xe2\xa5\x8f"}, {"RightUpTeeVector", "\xe2\xa5\x9c"}, {"RightUpVector", "\xe2\x86\xbe"},
    {"RightUpVectorBar", "\xe2\xa5\x94"}, {"RightVector", "\xe2\x87\x80"}, {"RightVectorBar", "\xe2\xa5\x93"}, {"Rightarrow", "\xe2\x87\x92"},
    {"Ropf", "\xe2\x84\x9d"}, {"RoundImplies", "\xe2\xa5\xb0"}, {"Rrightarrow", "\xe2\x87\x9b"}, {"Rscr", "\xe2\x84\x9b"},
    {"Rsh", "\xe2\x86\xb1"}, {"RuleDelayed", "\xe2\xa7\xb4"}, {"SHCHcy", "\xd0\xa9"}, {"SHcy", "\xd0\xa8"},
    {"SOFTcy", "\xd0\xac"}, {"Sacute", "\xc5\x9a"}, {"Sc", "\xe2\xaa\xbc"}, {"Scaron", "\xc5\xa0"},
    {"Scedil", "\xc5\x9e"}, {"Scirc", "\xc5\x9c"}, {"Scy", "\xd0\xa1"}, {"Sfr", "\xf0\x9d\x94\x96"},
    {"ShortDownArrow", "\xe2\x86\x93"}, {"ShortLeftArrow", "\xe2\x86\x90"}, {"ShortRightArrow", "\xe2\x86\x92"}, {"ShortUpArrow", "\xe2\x86\x91"},
    {"Sigma", "\xce\xa3"}, {"SmallCircle", "\xe2\x88\x98"}, {"Sopf", "\xf0\x9d\x95\x8a"}, {"Sqrt", "\xe2\x88\x9a"},
    {"Square", "\xe2\x96\xa1"}, {"SquareIntersection", "\xe2\x8a\x93"}, {"SquareSubset", "\xe2\x8a\x8f"}, {"SquareSubsetEqual", "\xe2\x8a\x91"},
    {"SquareSuperset", "\xe2\x8a\x90"}, {"SquareSupersetEqual", "\xe2\x8a\x92"}, {"SquareUnion", "\xe2\x8a\x94"}, {"Sscr", "\xf0\x9d\x92\xae"},
    {"Star", "\xe2\x8b\x86"}, {"Sub", "\xe2\x8b\x90"}, {"Subset", "\xe2\x8b\x90"}, {"SubsetEqual", "\xe2\x8a\x86"},
    {"Succeeds", "\xe2\x89\xbb"}, {"SucceedsEqual", "\xe2\xaa\xb0"}, {"SucceedsSlantEqual", "\xe2\x89\xbd"}, {"SucceedsTilde", "\xe2\x89\xbf"},
    {"SuchThat", "\xe2\x88\x8b"}, {"Sum", "\xe2\x88\x91"}, {"Sup", "\xe2\x8b\x91"}, {"Superset", "\xe2\x8a\x83"},
    {"SupersetEqual", "\xe2\x8a\x87"}, {"Supset", "\xe2\x8b\x91"}, {"THORN", "\xc3\x9e"}, {"TRADE", "\xe2\x84\xa2"},
    {"TSHcy", "\xd0\x8b"}, {"TScy", "\xd0\xa6"}, {"Tab", "\x09"}, {"Tau", "\xce\xa4"},
    {"Tcaron", "\xc5\xa4"}, {"Tcedil", "\xc5\xa2"}, {"Tcy", "\xd0\xa2"}, {"Tfr", "\xf0\x9d\x94\x97"},
    {"Therefore", "\xe2\x88\xb4"}, {"Theta", "\xce\x98"}, {"ThickSpace", "\xe2\x81\x9f\xe2\x80\x8a"}, {"ThinSpace", "\xe2\x80\x89"},
    {"Tilde", "\xe2\x88\xbc"}, {"TildeEqual", "\xe2\x89\x83"}, {"TildeFullEqual", "\xe2\x89\x85"}, {"TildeTilde", "\xe2\x89\x88"},
    {"Topf", "\xf0\x9d\x95\x8b"}, {"TripleDot", "\xe2\x83\x9b"}, {"Tscr", "\xf0\x9d\x92\xaf"}, {"Tstrok", "\xc5\xa6"},
    {"Uacute", "\xc3\x9a"}, {"Uarr", "\xe2\x86\x9f"}, {"Uarrocir", "\xe2\xa5\x89"}, {"Ubrcy", "\xd0\x8e"},
    {"Ubreve", "\xc5\xac"}, {"Ucirc", "\xc3\x9b"}, {"Ucy", "\xd0\xa3"}, {"Udblac", "\xc5\xb0"},
    {"Ufr", "\xf0\x9d\x94\x98"}, {"Ugrave", "\xc3\x99"}, {"Umacr", "\xc5\xaa"}, {"UnderBar", "\x5f"},
    {"UnderBrace", "\xe2\x8f\x9f"}, {"UnderBracket", "\xe2\x8e\xb5"}, {"UnderParenthesis", "\xe2\x8f\x9d"}, {"Union", "\xe2\x8b\x83"},
    {"UnionPlus", "\xe2\x8a\x8e"}, {"Uogon", "\xc5\xb2"}, {"Uopf", "\xf0\x9d\x95\x8c"}, {"UpArrow", "\xe2\x86\x91"},
    {"UpArrowBar", "\xe2\xa4\x92"}, {"UpArrowDownArrow", "\xe2\x87\x85"}, {"UpDownArrow", "\xe2\x86\x95"}, {"UpEquilibrium", "\xe2\xa5\xae"},
    {"UpTee", "\xe2\x8a\xa5"}, {"UpTeeArrow", "\xe2\x86\xa5"}, {"Uparrow", "\xe2\x87\x91"}, {"Updownarrow", "\xe2\x87\x95"},
    {"UpperLeftArrow", "\xe2\x86\x96"}, {"UpperRightArrow", "\xe2\x86\x97"}, {"Upsi", "\xcf\x92"}, {"Upsilon", "\xce\xa5"},
    {"Uring", "\xc5\xae"}, {"Uscr", "\xf0\x9d\x92\xb0"}, {"Utilde", "\xc5\xa8"}, {"Uuml", "\xc3\x9c"},
    {"VDash", "\xe2\x8a\xab"}, {"Vbar", "\xe2\xab\xab"}, {"Vcy", "\xd0\x92"}, {"Vdash", "\xe2\x8a\xa9"},
    {"Vdashl", "\xe2\xab\xa6"}, {"Vee", "\xe2\x8b\x81"}, {"Verbar", "\xe2\x80\x96"}, {"Vert", "\xe2\x80\x96"},
    {"VerticalBar", "\xe2\x88\xa3"}, {"VerticalLine", "\x7c"}, {"VerticalSeparator", "\xe2\x9d\x98"}, {"VerticalTilde", "\xe2\x89\x80"},
    {"VeryThinSpace", "\xe2\x80\x8a"}, {"Vfr", "\xf0\x9d\x94\x99"}, {"Vopf", "\xf0\x9d\x95\x8d"}, {"Vscr", "\xf0\x9d\x92\xb1"},
    {"Vvdash", "\xe2\x8a\xaa"}, {"Wcirc", "\xc5\xb4"}, {"Wedge", "\xe2\x8b\x80"}, {"Wfr", "\xf0\x9d\x94\x9a"},
    {"Wopf", "\xf0\x9d\x95\x8e"}, {"Wscr", "\xf0\x9d\x92\xb2"}, {"Xfr", "\xf0\x9d\x94\x9b"}, {"Xi", "\xce\x9e"},
    {"Xopf", "\xf0\x9d\x95\x8f"}, {"Xscr", "\xf0\x9d\x92\xb3"}, {"YAcy", "\xd0\xaf"}, {"YIcy", "\xd0\x87"},
    {"YUcy", "\xd0\xae"}, {"Yacute", "\xc3\x9d"}, {"Ycirc", "\xc5\xb6"}, {"Ycy", "\xd0\xab"},
    {"Yfr", "\xf0\x9d\x94\x9c"}, {"Yopf", "\xf0\x9d\x95\x90"}, {"Yscr", "\xf0\x9d\x92\xb4"}, {"Yuml", "\xc5\xb8"},
    {"ZHcy", "\xd0\x96"}, {"Zacute", "\xc5\xb9"}, {"Zcaron", "\xc5\xbd"}, {"Zcy", "\xd0\x97"},
    {"Zdot", "\xc5\xbb"}, {"ZeroWidthSpace", "\xe2\x80\x8b"}, {"Zeta", "\xce\x96"}, {"Zfr", "\xe2\x84\xa8"},
    {"Zopf", "\xe2\x84\xa4"}, {"Zscr", "\xf0\x9d\x92\xb5"}, {"aacute", "\xc3\xa1"}, {"abreve", "\xc4\x83"},
    {"ac", "\xe2\x88\xbe"}, {"acE", "\xe2\x88\xbe\xcc\xb3"}, {"acd", "\xe2\x88\xbf"}, {"acirc", "\xc3\xa2"},
    {"acute", "\xc2\xb4"}, {"acy", "\xd0\xb0"}, {"aelig", "\xc3\xa6"}, {"af", "\xe2\x81\xa1"},
    {"afr", "\xf0\x9d\x94\x9e"}, {"agrave", "\xc3\xa0"}, {"alefsym", "\xe2\x84\xb5"}, {"aleph", "\xe2\x84\xb5"},
    {"alpha", "\xce\xb1"}, {"amacr", "\xc4\x81"}, {"amalg", "\xe2\xa8\xbf"}, {"amp", "\x26"},
    {"and", "\xe2\x88\xa7"}, {"andand", "\xe2\xa9\x95"}, {"andd", "\xe2\xa9\x9c"}, {"andslope", "\xe2\xa9\x98"},
    {"andv", "\xe2\xa9\x9a"}, {"ang", "\xe2\x88\xa0"}, {"ange", "\xe2\xa6\xa4"}, {"angle", "\xe2\x88\xa0"},
    {"angmsd", "\xe2\x88\xa1"}, {"angmsdaa", "\xe2\xa6\xa8"}, {"angmsdab", "\xe2\xa6\xa9"}, {"angmsdac", "\xe2\xa6\xaa"},
    {"angmsdad", "\xe2\xa6\xab"}, {"angmsdae", "\xe2\xa6\xac"}, {"angmsdaf", "\xe2\xa6\xad"}, {"angmsdag", "\xe2\xa6\xae"},
    {"angmsdah", "\xe2\xa6\xaf"}, {"angrt", "\xe2\x88\x9f"}, {"angrtvb", "\xe2\x8a\xbe"}, {"angrtvbd", "\xe2\xa6\x9d"},
    {"angsph", "\xe2\x88\xa2"}, {"angst", "\xc3\x85"}, {"angzarr", "\xe2\x8d\xbc"}, {"aogon", "\xc4\x85"},
    {"aopf", "\xf0\x9d\x95\x92"}, {"ap", "\xe2\x89\x88"}, {"apE", "\xe2\xa9\xb0"}, {"apacir", "\xe2\xa9\xaf"},
    {"ape", "\xe2\x89\x8a"}, {"apid", "\xe2\x89\x8b"}, {"apos", "\x27"}, {"approx", "\xe2\x89\x88"},
    {"approxeq", "\xe2\x89\x8a"}, {"aring", "\xc3\xa5"}, {"ascr", "\xf0\x9d\x92\xb6"}, {"ast", "\x2a"},
    {"asymp", "\xe2\x89\x88"}, {"asympeq", "\xe2\x89\x8d"}, {"atilde", "\xc3\xa3"}, {"auml", "\xc3\xa4"},
    {"awconint", "\xe2\x88\xb3"}, {"awint", "\xe2\xa8\x91"}, {"bNot", "\xe2\xab\xad"}, {"backcong", "\xe2\x89\x8c"},
    {"backepsilon", "\xcf\xb6"}, {"backprime", "\xe2\x80\xb5"}, {"backsim", "\xe2\x88\xbd"}, {"backsimeq", "\xe2\x8b\x8d"},
    {"barvee", "\xe2\x8a\xbd"}, {"barwed", "\xe2\x8c\x85"}, {"barwedge", "\xe2\x8c\x85"}, {"bbrk", "\xe2\x8e\xb5"},
    {"bbrktbrk", "\xe2\x8e\xb6"}, {"bcong", "\xe2\x89\x8c"}, {"bcy", "\xd0\xb1"}, {"bdquo", "\xe2\x80\x9e"},
    {"becaus", "\xe2\x88\xb5"}, {"because", "\xe2\x88\xb5"}, {"bemptyv", "\xe2\xa6\xb0"}, {"bepsi", "\xcf\xb6"},
    {"bernou", "\xe2\x84\xac"}, {"beta", "\xce\xb2"}, {"beth", "\xe2\x84\xb6"}, {"between", "\xe2\x89\xac"},
    {"bfr", "\xf0\x9d\x94\x9f"}, {"bigcap", "\xe2\x8b\x82"}, {"bigcirc", "\xe2\x97\xaf"}, {"bigcup", "\xe2\x8b\x83"},
    {"bigodot", "\xe2\xa8\x80"}, {"bigoplus", "\xe2\xa8\x81"}, {"bigotimes", "\xe2\xa8\x82"}, {"bigsqcup", "\xe2\xa8\x86"},
    {"bigstar", "\xe2\x98\x85"}, {"bigtriangledown", "\xe2\x96\xbd"}, {"bigtriangleup", "\xe2\x96\xb3"}, {"biguplus", "\xe2\xa8\x84"},
    {"bigvee", "\xe2\x8b\x81"}, {"bigwedge", "\xe2\x8b\x80"}, {"bkarow", "\xe2\xa4\x8d"}, {"blacklozenge", "\xe2\xa7\xab"},
    {"blacksquare", "\xe2\x96\xaa"}, {"blacktriangle", "\xe2\x96\xb4"}, {"blacktriangledown", "\xe2\x96\xbe"}, {"blacktriangleleft", "\xe2\x97\x82"},
    {"blacktriangleright", "\xe2\x96\xb8"}, {"blank", "\xe2\x90\xa3"}, {"blk12", "\xe2\x96\x92"}, {"blk14", "\xe2\x96\x91"},
    {"blk34", "\xe2\x96\x93"}, {"block", "\xe2\x96\x88"}, {"bne", "\x3d\xe2\x83\xa5"}, {"bnequiv", "\xe2\x89\xa1\xe2\x83\xa5"},
    {"bnot", "\xe2\x8c\x90"}, {"bopf", "\xf0\x9d\x95\x93"}, {"bot", "\xe2\x8a\xa5"}, {"bottom", "\xe2\x8a\xa5"},
    {"bowtie", "\xe2\x8b\x88"}, {"boxDL", "\xe2\x95\x97"}, {"boxDR", "\xe2\x95\x94"}, {"boxDl", "\xe2\x95\x96"},
    {"boxDr", "\xe2\x95\x93"}, {"boxH", "\xe2\x95\x90"}, {"boxHD", "\xe2\x95\xa6"}, {"boxHU", "\xe2\x95\xa9"},
    {"boxHd", "\xe2\x95\xa4"}, {"boxHu", "\xe2\x95\xa7"}, {"boxUL", "\xe2\x95\x9d"}, {"boxUR", "\xe2\x95\x9a"},
    {"boxUl", "\xe2\x95\x9c"}, {"boxUr", "\xe2\x95\x99"}, {"boxV", "\xe2\x95\x91"}, {"boxVH", "\xe2\x95\xac"},
    {"boxVL", "\xe2\x95\xa3"}, {"boxVR", "\xe2\x95\xa0"}, {"boxVh", "\xe2\x95\xab"}, {"boxVl", "\xe2\x95\xa2"},
    {"boxVr", "\xe2\x95\x9f"}, {"boxbox", "\xe2\xa7\x89"}, {"boxdL", "\xe2\x95\x95"}, {"boxdR", "\xe2\x95\x92"},
    {"boxdl", "\xe2\x94\x90"}, {"boxdr", "\xe2\x94\x8c"}, {"boxh", "\xe2\x94\x80"}, {"boxhD", "\xe2\x95\xa5"},
    {"boxhU", "\xe2\x95\xa8"}, {"boxhd", "\xe2\x94\xac"}, {"boxhu", "\xe2\x94\xb4"}, {"boxminus", "\xe2\x8a\x9f"},
    {"boxplus", "\xe2\x8a\x9e"}, {"boxtimes", "\xe2\x8a\xa0"}, {"boxuL", "\xe2\x95\x9b"}, {"boxuR", "\xe2\x95\x98"},
    {"boxul", "\xe2\x94\x98"}, {"boxur", "\xe2\x94\x94"}, {"boxv", "\xe2\x94\x82"}, {"boxvH", "\xe2\x95\xaa"},
    {"boxvL", "\xe2\x95\xa1"}, {"boxvR", "\xe2\x95\x9e"}, {"boxvh", "\xe2\x94\xbc"}, {"boxvl", "\xe2\x94\xa4"},
    {"boxvr", "\xe2\x94\x9c"}, {"bprime", "\xe2\x80\xb5"}, {"breve", "\xcb\x98"}, {"brvbar", "\xc2\xa6"},
    {"bscr", "\xf0\x9d\x92\xb7"}, {"bsemi", "\xe2\x81\x8f"}, {"bsim", "\xe2\x88\xbd"}, {"bsime", "\xe2\x8b\x8d"},
    {"bsol", "\x5c"}, {"bsolb", "\xe2\xa7\x85"}, {"bsolhsub", "\xe2\x9f\x88"}, {"bull", "\xe2\x80\xa2"},
    {"bullet", "\xe2\x80\xa2"}, {"bump", "\xe2\x89\x8e"}, {"bumpE", "\xe2\xaa\xae"}, {"bumpe", "\xe2\x89\x8f"},
    {"bumpeq", "\xe2\x89\x8f"}, {"cacute", "\xc4\x87"}, {"cap", "\xe2\x88\xa9"}, {"capand", "\xe2\xa9\x84"},
    {"capbrcup", "\xe2\xa9\x89"}, {"capcap", "\xe2\xa9\x8b"}, {"capcup", "\xe2\xa9\x87"}, {"capdot", "\xe2\xa9\x80"},
    {"caps", "\xe2\x88\xa9\xef\xb8\x80"}, {"caret", "\xe2\x81\x81"}, {"caron", "\xcb\x87"}, {"ccaps", "\xe2\xa9\x8d"},
    {"ccaron", "\xc4\x8d"}, {"ccedil", "\xc3\xa7"}, {"ccirc", "\xc4\x89"}, {"ccups", "\xe2\xa9\x8c"},
    {"ccupssm", "\xe2\xa9\x90"}, {"cdot", "\xc4\x8b"}, {"cedil", "\xc2\xb8"}, {"cemptyv", "\xe2\xa6\xb2"},
    {"cent", "\xc2\xa2"}, {"centerdot", "\xc2\xb7"}, {"cfr", "\xf0\x9d\x94\xa0"}, {"chcy", "\xd1\x87"},
    {"check", "\xe2\x9c\x93"}, {"checkmark", "\xe2\x9c\x93"}, {"chi", "\xcf\x87"}, {"cir", "\xe2\x97\x8b"},
    {"cirE", "\xe2\xa7\x83"}, {"circ", "\xcb\x86"}, {"circeq", "\xe2\x89\x97"}, {"circlearrowleft", "\xe2\x86\xba"},
    {"circlearrowright", "\xe2\x86\xbb"}, {"circledR", "\xc2\xae"}, {"circledS", "\xe2\x93\x88"}, {"circledast", "\xe2\x8a\x9b"},
    {"circledcirc", "\xe2\x8a\x9a"}, {"circleddash", "\xe2\x8a\x9d"}, {"cire", "\xe2\x89\x97"}, {"cirfnint", "\xe2\xa8\x90"},
    {"cirmid", "\xe2\xab\xaf"}, {"cirscir", "\xe2\xa7\x82"}, {"clubs", "\xe2\x99\xa3"}, {"clubsuit", "\xe2\x99\xa3"},
    {"colon", "\x3a"}, {"colone", "\xe2\x89\x94"}, {"coloneq", "\xe2\x89\x94"}, {"comma", "\x2c"},
    {"commat", "\x40"}, {"comp", "\xe2\x88\x81"}, {"compfn", "\xe2\x88\x98"}, {"complement", "\xe2\x88\x81"},
    {"complexes", "\xe2\x84\x82"}, {"cong", "\xe2\x89\x85"}, {"congdot", "\xe2\xa9\xad"}, {"conint", "\xe2\x88\xae"},
    {"copf", "\xf0\x9d\x95\x94"}, {"coprod", "\xe2\x88\x90"}, {"copy", "\xc2\xa9"}, {"copysr", "\xe2\x84\x97"},
    {"crarr", "\xe2\x86\xb5"}, {"cross", "\xe2\x9c\x97"}, {"cscr", "\xf0\x9d\x92\xb8"}, {"csub", "\xe2\xab\x8f"},
    {"csube", "\xe2\xab\x91"}, {"csup", "\xe2\xab\x90"}, {"csupe", "\xe2\xab\x92"}, {"ctdot", "\xe2\x8b\xaf"},
    {"cudarrl", "\xe2\xa4\xb8"}, {"cudarrr", "\xe2\xa4\xb5"}, {"cuepr", "\xe2\x8b\x9e"}, {"cuesc", "\xe2\x8b\x9f"},
    {"cularr", "\xe2\x86\xb6"}, {"cularrp", "\xe2\xa4\xbd"}, {"cup", "\xe2\x88\xaa"}, {"cupbrcap", "\xe2\xa9\x88"},
    {"cupcap", "\xe2\xa9\x86"}, {"cupcup", "\xe2\xa9\x8a"}, {"cupdot", "\xe2\x8a\x8d"}, {"cupor", "\xe2\xa9\x85"},
    {"cups", "\xe2\x88\xaa\xef\xb8\x80"}, {"curarr", "\xe2\x86\xb7"}, {"curarrm", "\xe2\xa4\xbc"}, {"curlyeqprec", "\xe2\x8b\x9e"},
    {"curlyeqsucc", "\xe2\x8b\x9f"}, {"curlyvee", "\xe2\x8b\x8e"}, {"curlywedge", "\xe2\x8b\x8f"}, {"curren", "\xc2\xa4"},
    {"curvearrowleft", "\xe2\x86\xb6"}, {"curvearrowright", "\xe2\x86\xb7"}, {"cuvee", "\xe2\x8b\x8e"}, {"cuwed", "\xe2\x8b\x8f"},
    {"cwconint", "\xe2\x88\xb2"}, {"cwint", "\xe2\x88\xb1"}, {"cylcty", "\xe2\x8c\xad"}, {"dArr", "\xe2\x87\x93"},
    {"dHar", "\xe2\xa5\xa5"}, {"dagger", "\xe2\x80\xa0"}, {"daleth", "\xe2\x84\xb8"}, {"darr", "\xe2\x86\x93"},
    {"dash", "\xe2\x80\x90"}, {"dashv", "\xe2\x8a\xa3"}, {"dbkarow", "\xe2\xa4\x8f"}, {"dblac", "\xcb\x9d"},
    {"dcaron", "\xc4\x8f"}, {"dcy", "\xd0\xb4"}, {"dd", "\xe2\x85\x86"}, {"ddagger", "\xe2\x80\xa1"},
    {"ddarr", "\xe2\x87\x8a"}, {"ddotseq", "\xe2\xa9\xb7"}, {"deg", "\xc2\xb0"}, {"delta", "\xce\xb4"},
    {"demptyv", "\xe2\xa6\xb1"}, {"dfisht", "\xe2\xa5\xbf"}, {"dfr", "\xf0\x9d\x94\xa1"}, {"dharl", "\xe2\x87\x83"},
    {"dharr", "\xe2\x87\x82"}, {"diam", "\xe2\x8b\x84"}, {"diamond", "\xe2\x8b\x84"}, {"diamondsuit", "\xe2\x99\xa6"},
    {"diams", "\xe2\x99\xa6"}, {"die", "\xc2\xa8"}, {"digamma", "\xcf\x9d"}, {"disin", "\xe2\x8b\xb2"},
    {"div", "\xc3\xb7"}, {"divide", "\xc3\xb7"}, {"divideontimes", "\xe2\x8b\x87"}, {"divonx", "\xe2\x8b\x87"},
    {"djcy", "\xd1\x92"}, {"dlcorn", "\xe2\x8c\x9e"}, {"dlcrop", "\xe2\x8c\x8d"}, {"dollar", "\x24"},
    {"dopf", "\xf0\x9d\x95\x95"}, {"dot", "\xcb\x99"}, {"doteq", "\xe2\x89\x90"}, {"doteqdot", "\xe2\x89\x91"},
    {"dotminus", "\xe2\x88\xb8"}, {"dotplus", "\xe2\x88\x94"}, {"dotsquare", "\xe2\x8a\xa1"}, {"doublebarwedge", "\xe2\x8c\x86"},
    {"downarrow", "\xe2\x86\x93"}, {"downdownarrows", "\xe2\x87\x8a"}, {"downharpoonleft", "\xe2\x87\x83"}, {"downharpoonright", "\xe2\x87\x82"},
    {"drbkarow", "\xe2\xa4\x90"}, {"drcorn", "\xe2\x8c\x9f"}, {"drcrop", "\xe2\x8c\x8c"}, {"dscr", "\xf0\x9d\x92\xb9"},
    {"dscy", "\xd1\x95"}, {"dsol", "\xe2\xa7\xb6"}, {"dstrok", "\xc4\x91"}, {"dtdot", "\xe2\x8b\xb1"},
    {"dtri", "\xe2\x96\xbf"}, {"dtrif", "\xe2\x96\xbe"}, {"duarr", "\xe2\x87\xb5"}, {"duhar", "\xe2\xa5\xaf"},
    {"dwangle", "\xe2\xa6\xa6"}, {"dzcy", "\xd1\x9f"}, {"dzigrarr", "\xe2\x9f\xbf"}, {"eDDot", "\xe2\xa9\xb7"},
    {"eDot", "\xe2\x89\x91"}, {"eacute", "\xc3\xa9"}, {"easter", "\xe2\xa9\xae"}, {"ecaron", "\xc4\x9b"},
    {"ecir", "\xe2\x89\x96"}, {"ecirc", "\xc3\xaa"}, {"ecolon", "\xe2\x89\x95"}, {"ecy", "\xd1\x8d"},
    {"edot", "\xc4\x97"}, {"ee", "\xe2\x85\x87"}, {"efDot", "\xe2\x89\x92"}, {"efr", "\xf0\x9d\x94\xa2"},
    {"eg", "\xe2\xaa\x9a"}, {"egrave", "\xc3\xa8"}, {"egs", "\xe2\xaa\x96"}, {"egsdot", "\xe2\xaa\x98"},
    {"el", "\xe2\xaa\x99"}, {"elinters", "\xe2\x8f\xa7"}, {"ell", "\xe2\x84\x93"}, {"els", "\xe2\xaa\x95"},
    {"elsdot", "\xe2\xaa\x97"}, {"emacr", "\xc4\x93"}, {"empty", "\xe2\x88\x85"}, {"emptyset", "\xe2\x88\x85"},
    {"emptyv", "\xe2\x88\x85"}, {"emsp", "\xe2\x80\x83"}, {"emsp13", "\xe2\x80\x84"}, {"emsp14", "\xe2\x80\x85"},
    {"eng", "\xc5\x8b"}, {"ensp", "\xe2\x80\x82"}, {"eogon", "\xc4\x99"}, {"eopf", "\xf0\x9d\x95\x96"},
    {"epar", "\xe2\x8b\x95"}, {"eparsl", "\xe2\xa7\xa3"}, {"eplus", "\xe2\xa9\xb1"}, {"epsi", "\xce\xb5"},
    {"epsilon", "\xce\xb5"}, {"epsiv", "\xcf\xb5"}, {"eqcirc", "\xe2\x89\x96"}, {"eqcolon", "\xe2\x89\x95"},
    {"eqsim", "\xe2\x89\x82"}, {"eqslantgtr", "\xe2\xaa\x96"}, {"eqslantless", "\xe2\xaa\x95"}, {"equals", "\x3d"},
    {"equest", "\xe2\x89\x9f"}, {"equiv", "\xe2\x89\xa1"}, {"equivDD", "\xe2\xa9\xb8"}, {"eqvparsl", "\xe2\xa7\xa5"},
    {"erDot", "\xe2\x89\x93"}, {"erarr", "\xe2\xa5\xb1"}, {"escr", "\xe2\x84\xaf"}, {"esdot", "\xe2\x89\x90"},
    {"esim", "\xe2\x89\x82"}, {"eta", "\xce\xb7"}, {"eth", "\xc3\xb0"}, {"euml", "\xc3\xab"},
    {"euro", "\xe2\x82\xac"}, {"excl", "\x21"}, {"exist", "\xe2\x88\x83"}, {"expectation", "\xe2\x84\xb0"},
    {"exponentiale", "\xe2\x85\x87"}, {"fallingdotseq", "\xe2\x89\x92"}, {"fcy", "\xd1\x84"}, {"female", "\xe2\x99\x80"},
    {"ffilig", "\xef\xac\x83"}, {"fflig", "\xef\xac\x80"}, {"ffllig", "\xef\xac\x84"}, {"ffr", "\xf0\x9d\x94\xa3"},
    {"filig", "\xef\xac\x81"}, {"fjlig", "\x66\x6a"}, {"flat", "\xe2\x99\xad"}, {"fllig", "\xef\xac\x82"},
    {"fltns", "\xe2\x96\xb1"}, {"fnof", "\xc6\x92"}, {"fopf", "\xf0\x9d\x95\x97"}, {"forall", "\xe2\x88\x80"},
    {"fork", "\xe2\x8b\x94"}, {"forkv", "\xe2\xab\x99"}, {"fpartint", "\xe2\xa8\x8d"}, {"frac12", "\xc2\xbd"},
    {"frac13", "\xe2\x85\x93"}, {"frac14", "\xc2\xbc"}, {"frac15", "\xe2\x85\x95"}, {"frac16", "\xe2\x85\x99"},
    {"frac18", "\xe2\x85\x9b"}, {"frac23", "\xe2\x85\x94"}, {"frac25", "\xe2\x85\x96"}, {"frac34", "\xc2\xbe"},
    {"frac35", "\xe2\x85\x97"}, {"frac38", "\xe2\x85\x9c"}, {"frac45", "\xe2\x85\x98"}, {"frac56", "\xe2\x85\x9a"},
    {"frac58", "\xe2\x85\x9d"}, {"frac78", "\xe2\x85\x9e"}, {"frasl", "\xe2\x81\x84"}, {"frown", "\xe2\x8c\xa2"},
    {"fscr", "\xf0\x9d\x92\xbb"}, {"gE", "\xe2\x89\xa7"}, {"gEl", "\xe2\xaa\x8c"}, {"gacute", "\xc7\xb5"},
    {"gamma", "\xce\xb3"}, {"gammad", "\xcf\x9d"}, {"gap", "\xe2\xaa\x86"}, {"gbreve", "\xc4\x9f"},
    {"gcirc", "\xc4\x9d"}, {"gcy", "\xd0\xb3"}, {"gdot", "\xc4\xa1"}, {"ge", "\xe2\x89\xa5"},
    {"gel", "\xe2\x8b\x9b"}, {"geq", "\xe2\x89\xa5"}, {"geqq", "\xe2\x89\xa7"}, {"geqslant", "\xe2\xa9\xbe"},
    {"ges", "\xe2\xa9\xbe"}, {"gescc", "\xe2\xaa\xa9"}, {"gesdot", "\xe2\xaa\x80"}, {"gesdoto", "\xe2\xaa\x82"},
    {"gesdotol", "\xe2\xaa\x84"}, {"gesl", "\xe2\x8b\x9b\xef\xb8\x80"}, {"gesles", "\xe2\xaa\x94"}, {"gfr", "\xf0\x9d\x94\xa4"},
    {"gg", "\xe2\x89\xab"}, {"ggg", "\xe2\x8b\x99"}, {"gimel", "\xe2\x84\xb7"}, {"gjcy", "\xd1\x93"},
    {"gl", "\xe2\x89\xb7"}, {"glE", "\xe2\xaa\x92"}, {"gla", "\xe2\xaa\xa5"}, {"glj", "\xe2\xaa\xa4"},
    {"gnE", "\xe2\x89\xa9"}, {"gnap", "\xe2\xaa\x8a"}, {"gnapprox", "\xe2\xaa\x8a"}, {"gne", "\xe2\xaa\x88"},
    {"gneq", "\xe2\xaa\x88"}, {"gneqq", "\xe2\x89\xa9"}, {"gnsim", "\xe2\x8b\xa7"}, {"gopf", "\xf0\x9d\x95\x98"},
    {"grave", "\x60"}, {"gscr", "\xe2\x84\x8a"}, {"gsim", "\xe2\x89\xb3"}, {"gsime", "\xe2\xaa\x8e"},
    {"gsiml", "\xe2\xaa\x90"}, {"gt", "\x3e"}, {"gtcc", "\xe2\xaa\xa7"}, {"gtcir", "\xe2\xa9\xba"},
    {"gtdot", "\xe2\x8b\x97"}, {"gtlPar", "\xe2\xa6\x95"}, {"gtquest", "\xe2\xa9\xbc"}, {"gtrapprox", "\xe2\xaa\x86"},
    {"gtrarr", "\xe2\xa5\xb8"}, {"gtrdot", "\xe2\x8b\x97"}, {"gtreqless", "\xe2\x8b\x9b"}, {"gtreqqless", "\xe2\xaa\x8c"},
    {"gtrless", "\xe2\x89\xb7"}, {"gtrsim", "\xe2\x89\xb3"}, {"gvertneqq", "\xe2\x89\xa9\xef\xb8\x80"}, {"gvnE", "\xe2\x89\xa9\xef\xb8\x80"},
    {"hArr", "\xe2\x87\x94"}, {"hairsp", "\xe2\x80\x8a"}, {"half", "\xc2\xbd"}, {"hamilt", "\xe2\x84\x8b"},
    {"hardcy", "\xd1\x8a"}, {"harr", "\xe2\x86\x94"}, {"harrcir", "\xe2\xa5\x88"}, {"harrw", "\xe2\x86\xad"},
    {"hbar", "\xe2\x84\x8f"}, {"hcirc", "\xc4\xa5"}, {"hearts", "\xe2\x99\xa5"}, {"heartsuit", "\xe2\x99\xa5"},
    {"hellip", "\xe2\x80\xa6"}, {"hercon", "\xe2\x8a\xb9"}, {"hfr", "\xf0\x9d\x94\xa5"}, {"hksearow", "\xe2\xa4\xa5"},
    {"hkswarow", "\xe2\xa4\xa6"}, {"hoarr", "\xe2\x87\xbf"}, {"homtht", "\xe2\x88\xbb"}, {"hookleftarrow", "\xe2\x86\xa9"},
    {"hookrightarrow", "\xe2\x86\xaa"}, {"hopf", "\xf0\x9d\x95\x99"}, {"horbar", "\xe2\x80\x95"}, {"hscr", "\xf0\x9d\x92\xbd"},
    {"hslash", "\xe2\x84\x8f"}, {"hstrok", "\xc4\xa7"}, {"hybull", "\xe2\x81\x83"}, {"hyphen", "\xe2\x80\x90"},
    {"iacute", "\xc3\xad"}, {"ic", "\xe2\x81\xa3"}, {"icirc", "\xc3\xae"}, {"icy", "\xd0\xb8"},
    {"iecy", "\xd0\xb5"}, {"iexcl", "\xc2\xa1"}, {"iff", "\xe2\x87\x94"}, {"ifr", "\xf0\x9d\x94\xa6"},
    {"igrave", "\xc3\xac"}, {"ii", "\xe2\x85\x88"}, {"iiiint", "\xe2\xa8\x8c"}, {"iiint", "\xe2\x88\xad"},
    {"iinfin", "\xe2\xa7\x9c"}, {"iiota", "\xe2\x84\xa9"}, {"ijlig", "\xc4\xb3"}, {"imacr", "\xc4\xab"},
    {"image", "\xe2\x84\x91"}, {"imagline", "\xe2\x84\x90"}, {"imagpart", "\xe2\x84\x91"}, {"imath", "\xc4\xb1"},
    {"imof", "\xe2\x8a\xb7"}, {"imped", "\xc6\xb5"}, {"in", "\xe2\x88\x88"}, {"incare", "\xe2\x84\x85"},
    {"infin", "\xe2\x88\x9e"}, {"infintie", "\xe2\xa7\x9d"}, {"inodot", "\xc4\xb1"}, {"int", "\xe2\x88\xab"},
    {"intcal", "\xe2\x8a\xba"}, {"integers", "\xe2\x84\xa4"}, {"intercal", "\xe2\x8a\xba"}, {"intlarhk", "\xe2\xa8\x97"},
    {"intprod", "\xe2\xa8\xbc"}, {"iocy", "\xd1\x91"}, {"iogon", "\xc4\xaf"}, {"iopf", "\xf0\x9d\x95\x9a"},
    {"iota", "\xce\xb9"}, {"iprod", "\xe2\xa8\xbc"}, {"iquest", "\xc2\xbf"}, {"iscr", "\xf0\x9d\x92\xbe"},
    {"isin", "\xe2\x88\x88"}, {"isinE", "\xe2\x8b\xb9"}, {"isindot", "\xe2\x8b\xb5"}, {"isins", "\xe2\x8b\xb4"},
    {"isinsv", "\xe2\x8b\xb3"}, {"isinv", "\xe2\x88\x88"}, {"it", "\xe2\x81\xa2"}, {"itilde", "\xc4\xa9"},
    {"iukcy", "\xd1\x96"}, {"iuml", "\xc3\xaf"}, {"jcirc", "\xc4\xb5"}, {"jcy", "\xd0\xb9"},
    {"jfr", "\xf0\x9d\x94\xa7"}, {"jmath", "\xc8\xb7"}, {"jopf", "\xf0\x9d\x95\x9b"}, {"jscr", "\xf0\x9d\x92\xbf"},
    {"jsercy", "\xd1\x98"}, {"jukcy", "\xd1\x94"}, {"kappa", "\xce\xba"}, {"kappav", "\xcf\xb0"},
    {"kcedil", "\xc4\xb7"}, {"kcy", "\xd0\xba"}, {"kfr", "\xf0\x9d\x94\xa8"}, {"kgreen", "\xc4\xb8"},
    {"khcy", "\xd1\x85"}, {"kjcy", "\xd1\x9c"}, {"kopf", "\xf0\x9d\x95\x9c"}, {"kscr", "\xf0\x9d\x93\x80"},
    {"lAarr", "\xe2\x87\x9a"}, {"lArr", "\xe2\x87\x90"}, {"lAtail", "\xe2\xa4\x9b"}, {"lBarr", "\xe2\xa4\x8e"},
    {"lE", "\xe2\x89\xa6"}, {"lEg", "\xe2\xaa\x8b"}, {"lHar", "\xe2\xa5\xa2"}, {"lacute", "\xc4\xba"},
    {"laemptyv", "\xe2\xa6\xb4"}, {"lagran", "\xe2\x84\x92"}, {"lambda", "\xce\xbb"}, {"lang", "\xe2\x9f\xa8"},
    {"langd", "\xe2\xa6\x91"}, {"langle", "\xe2\x9f\xa8"}, {"lap", "\xe2\xaa\x85"}, {"laquo", "\xc2\xab"},
    {"larr", "\xe2\x86\x90"}, {"larrb", "\xe2\x87\xa4"}, {"larrbfs", "\xe2\xa4\x9f"}, {"larrfs", "\xe2\xa4\x9d"},
    {"larrhk", "\xe2\x86\xa9"}, {"larrlp", "\xe2\x86\xab"}, {"larrpl", "\xe2\xa4\xb9"}, {"larrsim", "\xe2\xa5\xb3"},
    {"larrtl", "\xe2\x86\xa2"}, {"lat", "\xe2\xaa\xab"}, {"latail", "\xe2\xa4\x99"}, {"late", "\xe2\xaa\xad"},
    {"lates", "\xe2\xaa\xad\xef\xb8\x80"}, {"lbarr", "\xe2\xa4\x8c"}, {"lbbrk", "\xe2\x9d\xb2"}, {"lbrace", "\x7b"},
    {"lbrack", "\x5b"}, {"lbrke", "\xe2\xa6\x8b"}, {"lbrksld", "\xe2\xa6\x8f"}, {"lbrkslu", "\xe2\xa6\x8d"},
    {"lcaron", "\xc4\xbe"}, {"lcedil", "\xc4\xbc"}, {"lceil", "\xe2\x8c\x88"}, {"lcub", "\x7b"},
    {"lcy", "\xd0\xbb"}, {"ldca", "\xe2\xa4\xb6"}, {"ldquo", "\xe2\x80\x9c"}, {"ldquor", "\xe2\x80\x9e"},
    {"ldrdhar", "\xe2\xa5\xa7"}, {"ldrushar", "\xe2\xa5\x8b"}, {"ldsh", "\xe2\x86\xb2"}, {"le", "\xe2\x89\xa4"},
    {"leftarrow", "\xe2\x86\x90"}, {"leftarrowtail", "\xe2\x86\xa2"}, {"leftharpoondown", "\xe2\x86\xbd"}, {"leftharpoonup", "\xe2\x86\xbc"},
    {"leftleftarrows", "\xe2\x87\x87"}, {"leftrightarrow", "\xe2\x86\x94"}, {"leftrightarrows", "\xe2\x87\x86"}, {"leftrightharpoons", "\xe2\x87\x8b"},
    {"leftrightsquigarrow", "\xe2\x86\xad"}, {"leftthreetimes", "\xe2\x8b\x8b"}, {"leg", "\xe2\x8b\x9a"}, {"leq", "\xe2\x89\xa4"},
    {"leqq", "\xe2\x89\xa6"}, {"leqslant", "\xe2\xa9\xbd"}, {"les", "\xe2\xa9\xbd"}, {"lescc", "\xe2\xaa\xa8"},
    {"lesdot", "\xe2\xa9\xbf"}, {"lesdoto", "\xe2\xaa\x81"}, {"lesdotor", "\xe2\xaa\x83"}, {"lesg", "\xe2\x8b\x9a\xef\xb8\x80"},
    {"lesges", "\xe2\xaa\x93"}, {"lessapprox", "\xe2\xaa\x85"}, {"lessdot", "\xe2\x8b\x96"}, {"lesseqgtr", "\xe2\x8b\x9a"},
    {"lesseqqgtr", "\xe2\xaa\x8b"}, {"lessgtr", "\xe2\x89\xb6"}, {"lesssim", "\xe2\x89\xb2"}, {"lfisht", "\xe2\xa5\xbc"},
    {"lfloor", "\xe2\x8c\x8a"}, {"lfr", "\xf0\x9d\x94\xa9"}, {"lg", "\xe2\x89\xb6"}, {"lgE", "\xe2\xaa\x91"},
    {"lhard", "\xe2\x86\xbd"}, {"lharu", "\xe2\x86\xbc"}, {"lharul", "\xe2\xa5\xaa"}, {"lhblk", "\xe2\x96\x84"},
    {"ljcy", "\xd1\x99"}, {"ll", "\xe2\x89\xaa"}, {"llarr", "\xe2\x87\x87"}, {"llcorner", "\xe2\x8c\x9e"},
    {"llhard", "\xe2\xa5\xab"}, {"lltri", "\xe2\x97\xba"}, {"lmidot", "\xc5\x80"}, {"lmoust", "\xe2\x8e\xb0"},
    {"lmoustache", "\xe2\x8e\xb0"}, {"lnE", "\xe2\x89\xa8"}, {"lnap", "\xe2\xaa\x89"}, {"lnapprox", "\xe2\xaa\x89"},
    {"lne", "\xe2\xaa\x87"}, {"lneq", "\xe2\xaa\x87"}, {"lneqq", "\xe2\x89\xa8"}, {"lnsim", "\xe2\x8b\xa6"},
    {"loang", "\xe2\x9f\xac"}, {"loarr", "\xe2\x87\xbd"}, {"lobrk", "\xe2\x9f\xa6"}, {"longleftarrow", "\xe2\x9f\xb5"},
    {"longleftrightarrow", "\xe2\x9f\xb7"}, {"longmapsto", "\xe2\x9f\xbc"}, {"longrightarrow", "\xe2\x9f\xb6"}, {"looparrowleft", "\xe2\x86\xab"},
    {"looparrowright", "\xe2\x86\xac"}, {"lopar", "\xe2\xa6\x85"}, {"lopf", "\xf0\x9d\x95\x9d"}, {"loplus", "\xe2\xa8\xad"},
    {"lotimes", "\xe2\xa8\xb4"}, {"lowast", "\xe2\x88\x97"}, {"lowbar", "\x5f"}, {"loz", "\xe2\x97\x8a"},
    {"lozenge", "\xe2\x97\x8a"}, {"lozf", "\xe2\xa7\xab"}, {"lpar", "\x28"}, {"lparlt", "\xe2\xa6\x93"},
    {"lrarr", "\xe2\x87\x86"}, {"lrcorner", "\xe2\x8c\x9f"}, {"lrhar", "\xe2\x87\x8b"}, {"lrhard", "\xe2\xa5\xad"},
    {"lrm", "\xe2\x80\x8e"}, {"lrtri", "\xe2\x8a\xbf"}, {"lsaquo", "\xe2\x80\xb9"}, {"lscr", "\xf0\x9d\x93\x81"},
    {"lsh", "\xe2\x86\xb0"}, {"lsim", "\xe2\x89\xb2"}, {"lsime", "\xe2\xaa\x8d"}, {"lsimg", "\xe2\xaa\x8f"},
    {"lsqb", "\x5b"}, {"lsquo", "\xe2\x80\x98"}, {"lsquor", "\xe2\x80\x9a"}, {"lstrok", "\xc5\x82"},
    {"lt", "\x3c"}, {"ltcc", "\xe2\xaa\xa6"}, {"ltcir", "\xe2\xa9\xb9"}, {"ltdot", "\xe2\x8b\x96"},
    {"lthree", "\xe2\x8b\x8b"}, {"ltimes", "\xe2\x8b\x89"}, {"ltlarr", "\xe2\xa5\xb6"}, {"ltquest", "\xe2\xa9\xbb"},
    {"ltrPar", "\xe2\xa6\x96"}, {"ltri", "\xe2\x97\x83"}, {"ltrie", "\xe2\x8a\xb4"}, {"ltrif", "\xe2\x97\x82"},
    {"lurdshar", "\xe2\xa5\x8a"}, {"luruhar", "\xe2\xa5\xa6"}, {"lvertneqq", "\xe2\x89\xa8\xef\xb8\x80"}, {"lvnE", "\xe2\x89\xa8\xef\xb8\x80"},
    {"mDDot", "\xe2\x88\xba"}, {"macr", "\xc2\xaf"}, {"male", "\xe2\x99\x82"}, {"malt", "\xe2\x9c\xa0"},
    {"maltese", "\xe2\x9c\xa0"}, {"map", "\xe2\x86\xa6"}, {"mapsto", "\xe2\x86\xa6"}, {"mapstodown", "\xe2\x86\xa7"},
    {"mapstoleft", "\xe2\x86\xa4"}, {"mapstoup", "\xe2\x86\xa5"}, {"marker", "\xe2\x96\xae"}, {"mcomma", "\xe2\xa8\xa9"},
    {"mcy", "\xd0\xbc"}, {"mdash", "\xe2\x80\x94"}, {"measuredangle", "\xe2\x88\xa1"}, {"mfr", "\xf0\x9d\x94\xaa"},
    {"mho", "\xe2\x84\xa7"}, {"micro", "\xc2\xb5"}, {"mid", "\xe2\x88\xa3"}, {"midast", "\x2a"},
    {"midcir", "\xe2\xab\xb0"}, {"middot", "\xc2\xb7"}, {"minus", "\xe2\x88\x92"}, {"minusb", "\xe2\x8a\x9f"},
    {"minusd", "\xe2\x88\xb8"}, {"minusdu", "\xe2\xa8\xaa"}, {"mlcp", "\xe2\xab\x9b"}, {"mldr", "\xe2\x80\xa6"},
    {"mnplus", "\xe2\x88\x93"}, {"models", "\xe2\x8a\xa7"}, {"mopf", "\xf0\x9d\x95\x9e"}, {"mp", "\xe2\x88\x93"},
    {"mscr", "\xf0\x9d\x93\x82"}, {"mstpos", "\xe2\x88\xbe"}, {"mu", "\xce\xbc"}, {"multimap", "\xe2\x8a\xb8"},
    {"mumap", "\xe2\x8a\xb8"}, {"nGg", "\xe2\x8b\x99\xcc\xb8"}, {"nGt", "\xe2\x89\xab\xe2\x83\x92"}, {"nGtv", "\xe2\x89\xab\xcc\xb8"},
    {"nLeftarrow", "\xe2\x87\x8d"}, {"nLeftrightarrow", "\xe2\x87\x8e"}, {"nLl", "\xe2\x8b\x98\xcc\xb8"}, {"nLt", "\xe2\x89\xaa\xe2\x83\x92"},
    {"nLtv", "\xe2\x89\xaa\xcc\xb8"}, {"nRightarrow", "\xe2\x87\x8f"}, {"nVDash", "\xe2\x8a\xaf"}, {"nVdash", "\xe2\x8a\xae"},
    {"nabla", "\xe2\x88\x87"}, {"nacute", "\xc5\x84"}, {"nang", "\xe2\x88\xa0\xe2\x83\x92"}, {"nap", "\xe2\x89\x89"},
    {"napE", "\xe2\xa9\xb0\xcc\xb8"}, {"napid", "\xe2\x89\x8b\xcc\xb8"}, {"napos", "\xc5\x89"}, {"napprox", "\xe2\x89\x89"},
    {"natur", "\xe2\x99\xae"}, {"natural", "\xe2\x99\xae"}, {"naturals", "\xe2\x84\x95"}, {"nbsp", "\xc2\xa0"},
    {"nbump", "\xe2\x89\x8e\xcc\xb8"}, {"nbumpe", "\xe2\x89\x8f\xcc\xb8"}, {"ncap", "\xe2\xa9\x83"}, {"ncaron", "\xc5\x88"},
    {"ncedil", "\xc5\x86"}, {"ncong", "\xe2\x89\x87"}, {"ncongdot", "\xe2\xa9\xad\xcc\xb8"}, {"ncup", "\xe2\xa9\x82"},
    {"ncy", "\xd0\xbd"}, {"ndash", "\xe2\x80\x93"}, {"ne", "\xe2\x89\xa0"}, {"neArr", "\xe2\x87\x97"},
    {"nearhk", "\xe2\xa4\xa4"}, {"nearr", "\xe2\x86\x97"}, {"nearrow", "\xe2\x86\x97"}, {"nedot", "\xe2\x89\x90\xcc\xb8"},
    {"nequiv", "\xe2\x89\xa2"}, {"nesear", "\xe2\xa4\xa8"}, {"nesim", "\xe2\x89\x82\xcc\xb8"}, {"nexist", "\xe2\x88\x84"},
    {"nexists", "\xe2\x88\x84"}, {"nfr", "\xf0\x9d\x94\xab"}, {"ngE", "\xe2\x89\xa7\xcc\xb8"}, {"nge", "\xe2\x89\xb1"},
    {"ngeq", "\xe2\x89\xb1"}, {"ngeqq", "\xe2\x89\xa7\xcc\xb8"}, {"ngeqslant", "\xe2\xa9\xbe\xcc\xb8"}, {"nges", "\xe2\xa9\xbe\xcc\xb8"},
    {"ngsim", "\xe2\x89\xb5"}, {"ngt", "\xe2\x89\xaf"}, {"ngtr", "\xe2\x89\xaf"}, {"nhArr", "\xe2\x87\x8e"},
    {"nharr", "\xe2\x86\xae"}, {"nhpar", "\xe2\xab\xb2"}, {"ni", "\xe2\x88\x8b"}, {"nis", "\xe2\x8b\xbc"},
    {"nisd", "\xe2\x8b\xba"}, {"niv", "\xe2\x88\x8b"}, {"njcy", "\xd1\x9a"}, {"nlArr", "\xe2\x87\x8d"},
    {"nlE", "\xe2\x89\xa6\xcc\xb8"}, {"nlarr", "\xe2\x86\x9a"}, {"nldr", "\xe2\x80\xa5"}, {"nle", "\xe2\x89\xb0"},
    {"nleftarrow", "\xe2\x86\x9a"}, {"nleftrightarrow", "\xe2\x86\xae"}, {"nleq", "\xe2\x89\xb0"}, {"nleqq", "\xe2\x89\xa6\xcc\xb8"},
    {"nleqslant", "\xe2\xa9\xbd\xcc\xb8"}, {"nles", "\xe2\xa9\xbd\xcc\xb8"}, {"nless", "\xe2\x89\xae"}, {"nlsim", "\xe2\x89\xb4"},
    {"nlt", "\xe2\x89\xae"}, {"nltri", "\xe2\x8b\xaa"}, {"nltrie", "\xe2\x8b\xac"}, {"nmid", "\xe2\x88\xa4"},
    {"nopf", "\xf0\x9d\x95\x9f"}, {"not", "\xc2\xac"}, {"notin", "\xe2\x88\x89"}, {"notinE", "\xe2\x8b\xb9\xcc\xb8"},
    {"notindot", "\xe2\x8b\xb5\xcc\xb8"}, {"notinva", "\xe2\x88\x89"}, {"notinvb", "\xe2\x8b\xb7"}, {"notinvc", "\xe2\x8b\xb6"},
    {"notni", "\xe2\x88\x8c"}, {"notniva", "\xe2\x88\x8c"}, {"notnivb", "\xe2\x8b\xbe"}, {"notnivc", "\xe2\x8b\xbd"},
    {"npar", "\xe2\x88\xa6"}, {"nparallel", "\xe2\x88\xa6"}, {"nparsl", "\xe2\xab\xbd\xe2\x83\xa5"}, {"npart", "\xe2\x88\x82\xcc\xb8"},
    {"npolint", "\xe2\xa8\x94"}, {"npr", "\xe2\x8a\x80"}, {"nprcue", "\xe2\x8b\xa0"}, {"npre", "\xe2\xaa\xaf\xcc\xb8"},
    {"nprec", "\xe2\x8a\x80"}, {"npreceq", "\xe2\xaa\xaf\xcc\xb8"}, {"nrArr", "\xe2\x87\x8f"}, {"nrarr", "\xe2\x86\x9b"},
    {"nrarrc", "\xe2\xa4\xb3\xcc\xb8"}, {"nrarrw", "\xe2\x86\x9d\xcc\xb8"}, {"nrightarrow", "\xe2\x86\x9b"}, {"nrtri", "\xe2\x8b\xab"},
    {"nrtrie", "\xe2\x8b\xad"}, {"nsc", "\xe2\x8a\x81"}, {"nsccue", "\xe2\x8b\xa1"}, {"nsce", "\xe2\xaa\xb0\xcc\xb8"},
    {"nscr", "\xf0\x9d\x93\x83"}, {"nshortmid", "\xe2\x88\xa4"}, {"nshortparallel", "\xe2\x88\xa6"}, {"nsim", "\xe2\x89\x81"},
    {"nsime", "\xe2\x89\x84"}, {"nsimeq", "\xe2\x89\x84"}, {"nsmid", "\xe2\x88\xa4"}, {"nspar", "\xe2\x88\xa6"},
    {"nsqsube", "\xe2\x8b\xa2"}, {"nsqsupe", "\xe2\x8b\xa3"}, {"nsub", "\xe2\x8a\x84"}, {"nsubE", "\xe2\xab\x85\xcc\xb8"},
    {"nsube", "\xe2\x8a\x88"}, {"nsubset", "\xe2\x8a\x82\xe2\x83\x92"}, {"nsubseteq", "\xe2\x8a\x88"}, {"nsubseteqq", "\xe2\xab\x85\xcc\xb8"},
    {"nsucc", "\xe2\x8a\x81"}, {"nsucceq", "\xe2\xaa\xb0\xcc\xb8"}, {"nsup", "\xe2\x8a\x85"}, {"nsupE", "\xe2\xab\x86\xcc\xb8"},
    {"nsupe", "\xe2\x8a\x89"}, {"nsupset", "\xe2\x8a\x83\xe2\x83\x92"}, {"nsupseteq", "\xe2\x8a\x89"}, {"nsupseteqq", "\xe2\xab\x86\xcc\xb8"},
    {"ntgl", "\xe2\x89\xb9"}, {"ntilde", "\xc3\xb1"}, {"ntlg", "\xe2\x89\xb8"}, {"ntriangleleft", "\xe2\x8b\xaa"},
    {"ntrianglelefteq", "\xe2\x8b\xac"}, {"ntriangleright", "\xe2\x8b\xab"}, {"ntrianglerighteq", "\xe2\x8b\xad"}, {"nu", "\xce\xbd"},
    {"num", "\x23"}, {"numero", "\xe2\x84\x96"}, {"numsp", "\xe2\x80\x87"}, {"nvDash", "\xe2\x8a\xad"},
    {"nvHarr", "\xe2\xa4\x84"}, {"nvap", "\xe2\x89\x8d\xe2\x83\x92"}, {"nvdash", "\xe2\x8a\xac"}, {"nvge", "\xe2\x89\xa5\xe2\x83\x92"},
    {"nvgt", "\x3e\xe2\x83\x92"}, {"nvinfin", "\xe2\xa7\x9e"}, {"nvlArr", "\xe2\xa4\x82"}, {"nvle", "\xe2\x89\xa4\xe2\x83\x92"},
    {"nvlt", "\x3c\xe2\x83\x92"}, {"nvltrie", "\xe2\x8a\xb4\xe2\x83\x92"}, {"nvrArr", "\xe2\xa4\x83"}, {"nvrtrie", "\xe2\x8a\xb5\xe2\x83\x92"},
    {"nvsim", "\xe2\x88\xbc\xe2\x83\x92"}, {"nwArr", "\xe2\x87\x96"}, {"nwarhk", "\xe2\xa4\xa3"}, {"nwarr", "\xe2\x86\x96"},
    {"nwarrow", "\xe2\x86\x96"}, {"nwnear", "\xe2\xa4\xa7"}, {"oS", "\xe2\x93\x88"}, {"oacute", "\xc3\xb3"},
    {"oast", "\xe2\x8a\x9b"}, {"ocir", "\xe2\x8a\x9a"}, {"ocirc", "\xc3\xb4"}, {"ocy", "\xd0\xbe"},
    {"odash", "\xe2\x8a\x9d"}, {"odblac", "\xc5\x91"}, {"odiv", "\xe2\xa8\xb8"}, {"odot", "\xe2\x8a\x99"},
    {"odsold", "\xe2\xa6\xbc"}, {"oelig", "\xc5\x93"}, {"ofcir", "\xe2\xa6\xbf"}, {"ofr", "\xf0\x9d\x94\xac"},
    {"ogon", "\xcb\x9b"}, {"ograve", "\xc3\xb2"}, {"ogt", "\xe2\xa7\x81"}, {"ohbar", "\xe2\xa6\xb5"},
    {"ohm", "\xce\xa9"}, {"oint", "\xe2\x88\xae"}, {"olarr", "\xe2\x86\xba"}, {"olcir", "\xe2\xa6\xbe"},
    {"olcross", "\xe2\xa6\xbb"}, {"oline", "\xe2\x80\xbe"}, {"olt", "\xe2\xa7\x80"}, {"omacr", "\xc5\x8d"},
    {"omega", "\xcf\x89"}, {"omicron", "\xce\xbf"}, {"omid", "\xe2\xa6\xb6"}, {"ominus", "\xe2\x8a\x96"},
    {"oopf", "\xf0\x9d\x95\xa0"}, {"opar", "\xe2\xa6\xb7"}, {"operp", "\xe2\xa6\xb9"}, {"oplus", "\xe2\x8a\x95"},
    {"or", "\xe2\x88\xa8"}, {"orarr", "\xe2\x86\xbb"}, {"ord", "\xe2\xa9\x9d"}, {"order", "\xe2\x84\xb4"},
    {"orderof", "\xe2\x84\xb4"}, {"ordf", "\xc2\xaa"}, {"ordm", "\xc2\xba"}, {"origof", "\xe2\x8a\xb6"},
    {"oror", "\xe2\xa9\x96"}, {"orslope", "\xe2\xa9\x97"}, {"orv", "\xe2\xa9\x9b"}, {"oscr", "\xe2\x84\xb4"},
    {"oslash", "\xc3\xb8"}, {"osol", "\xe2\x8a\x98"}, {"otilde", "\xc3\xb5"}, {"otimes", "\xe2\x8a\x97"},
    {"otimesas", "\xe2\xa8\xb6"}, {"ouml", "\xc3\xb6"}, {"ovbar", "\xe2\x8c\xbd"}, {"par", "\xe2\x88\xa5"},
    {"para", "\xc2\xb6"}, {"parallel", "\xe2\x88\xa5"}, {"parsim", "\xe2\xab\xb3"}, {"parsl", "\xe2\xab\xbd"},
    {"part", "\xe2\x88\x82"}, {"pcy", "\xd0\xbf"}, {"percnt", "\x25"}, {"period", "\x2e"},
    {"permil", "\xe2\x80\xb0"}, {"perp", "\xe2\x8a\xa5"}, {"pertenk", "\xe2\x80\xb1"}, {"pfr", "\xf0\x9d\x94\xad"},
    {"phi", "\xcf\x86"}, {"phiv", "\xcf\x95"}, {"phmmat", "\xe2\x84\xb3"}, {"phone", "\xe2\x98\x8e"},
    {"pi", "\xcf\x80"}, {"pitchfork", "\xe2\x8b\x94"}, {"piv", "\xcf\x96"}, {"planck", "\xe2\x84\x8f"},
    {"planckh", "\xe2\x84\x8e"}, {"plankv", "\xe2\x84\x8f"}, {"plus", "\x2b"}, {"plusacir", "\xe2\xa8\xa3"},
    {"plusb", "\xe2\x8a\x9e"}, {"pluscir", "\xe2\xa8\xa2"}, {"plusdo", "\xe2\x88\x94"}, {"plusdu", "\xe2\xa8\xa5"},
    {"pluse", "\xe2\xa9\xb2"}, {"plusmn", "\xc2\xb1"}, {"plussim", "\xe2\xa8\xa6"}, {"plustwo", "\xe2\xa8\xa7"},
    {"pm", "\xc2\xb1"}, {"pointint", "\xe2\xa8\x95"}, {"popf", "\xf0\x9d\x95\xa1"}, {"pound", "\xc2\xa3"},
    {"pr", "\xe2\x89\xba"}, {"prE", "\xe2\xaa\xb3"}, {"prap", "\xe2\xaa\xb7"}, {"prcue", "\xe2\x89\xbc"},
    {"pre", "\xe2\xaa\xaf"}, {"prec", "\xe2\x89\xba"}, {"precapprox", "\xe2\xaa\xb7"}, {"preccurlyeq", "\xe2\x89\xbc"},
    {"preceq", "\xe2\xaa\xaf"}, {"precnapprox", "\xe2\xaa\xb9"}, {"precneqq", "\xe2\xaa\xb5"}, {"precnsim", "\xe2\x8b\xa8"},
    {"precsim", "\xe2\x89\xbe"}, {"prime", "\xe2\x80\xb2"}, {"primes", "\xe2\x84\x99"}, {"prnE", "\xe2\xaa\xb5"},
    {"prnap", "\xe2\xaa\xb9"}, {"prnsim", "\xe2\x8b\xa8"}, {"prod", "\xe2\x88\x8f"}, {"profalar", "\xe2\x8c\xae"},
    {"profline", "\xe2\x8c\x92"}, {"profsurf", "\xe2\x8c\x93"}, {"prop", "\xe2\x88\x9d"}, {"propto", "\xe2\x88\x9d"},
    {"prsim", "\xe2\x89\xbe"}, {"prurel", "\xe2\x8a\xb0"}, {"pscr", "\xf0\x9d\x93\x85"}, {"psi", "\xcf\x88"},
    {"puncsp", "\xe2\x80\x88"}, {"qfr", "\xf0\x9d\x94\xae"}, {"qint", "\xe2\xa8\x8c"}, {"qopf", "\xf0\x9d\x95\xa2"},
    {"qprime", "\xe2\x81\x97"}, {"qscr", "\xf0\x9d\x93\x86"}, {"quaternions", "\xe2\x84\x8d"}, {"quatint", "\xe2\xa8\x96"},
    {"quest", "\x3f"}, {"questeq", "\xe2\x89\x9f"}, {"quot", "\x22"}, {"rAarr", "\xe2\x87\x9b"},
    {"rArr", "\xe2\x87\x92"}, {"rAtail", "\xe2\xa4\x9c"}, {"rBarr", "\xe2\xa4\x8f"}, {"rHar", "\xe2\xa5\xa4"},
    {"race", "\xe2\x88\xbd\xcc\xb1"}, {"racute", "\xc5\x95"}, {"radic", "\xe2\x88\x9a"}, {"raemptyv", "\xe2\xa6\xb3"},
    {"rang", "\xe2\x9f\xa9"}, {"rangd", "\xe2\xa6\x92"}, {"range", "\xe2\xa6\xa5"}, {"rangle", "\xe2\x9f\xa9"},
    {"raquo", "\xc2\xbb"}, {"rarr", "\xe2\x86\x92"}, {"rarrap", "\xe2\xa5\xb5"}, {"rarrb", "\xe2\x87\xa5"},
    {"rarrbfs", "\xe2\xa4\xa0"}, {"rarrc", "\xe2\xa4\xb3"}, {"rarrfs", "\xe2\xa4\x9e"}, {"rarrhk", "\xe2\x86\xaa"},
    {"rarrlp", "\xe2\x86\xac"}, {"rarrpl", "\xe2\xa5\x85"}, {"rarrsim", "\xe2\xa5\xb4"}, {"rarrtl", "\xe2\x86\xa3"},
    {"rarrw", "\xe2\x86\x9d"}, {"ratail", "\xe2\xa4\x9a"}, {"ratio", "\xe2\x88\xb6"}, {"rationals", "\xe2\x84\x9a"},
    {"rbarr", "\xe2\xa4\x8d"}, {"rbbrk", "\xe2\x9d\xb3"}, {"rbrace", "\x7d"}, {"rbrack", "\x5d"},
    {"rbrke", "\xe2\xa6\x8c"}, {"rbrksld", "\xe2\xa6\x8e"}, {"rbrkslu", "\xe2\xa6\x90"}, {"rcaron", "\xc5\x99"},
    {"rcedil", "\xc5\x97"}, {"rceil", "\xe2\x8c\x89"}, {"rcub", "\x7d"}, {"rcy", "\xd1\x80"},
    {"rdca", "\xe2\xa4\xb7"}, {"rdldhar", "\xe2\xa5\xa9"}, {"rdquo", "\xe2\x80\x9d"}, {"rdquor", "\xe2\x80\x9d"},
    {"rdsh", "\xe2\x86\xb3"}, {"real", "\xe2\x84\x9c"}, {"realine", "\xe2\x84\x9b"}, {"realpart", "\xe2\x84\x9c"},
    {"reals", "\xe2\x84\x9d"}, {"rect", "\xe2\x96\xad"}, {"reg", "\xc2\xae"}, {"rfisht", "\xe2\xa5\xbd"},
    {"rfloor", "\xe2\x8c\x8b"}, {"rfr", "\xf0\x9d\x94\xaf"}, {"rhard", "\xe2\x87\x81"}, {"rharu", "\xe2\x87\x80"},
    {"rharul", "\xe2\xa5\xac"}, {"rho", "\xcf\x81"}, {"rhov", "\xcf\xb1"}, {"rightarrow", "\xe2\x86\x92"},
    {"rightarrowtail", "\xe2\x86\xa3"}, {"rightharpoondown", "\xe2\x87\x81"}, {"rightharpoonup", "\xe2\x87\x80"}, {"rightleftarrows", "\xe2\x87\x84"},
    {"rightleftharpoons", "\xe2\x87\x8c"}, {"rightrightarrows", "\xe2\x87\x89"}, {"rightsquigarrow", "\xe2\x86\x9d"}, {"rightthreetimes", "\xe2\x8b\x8c"},
    {"ring", "\xcb\x9a"}, {"risingdotseq", "\xe2\x89\x93"}, {"rlarr", "\xe2\x87\x84"}, {"rlhar", "\xe2\x87\x8c"},
    {"rlm", "\xe2\x80\x8f"}, {"rmoust", "\xe2\x8e\xb1"}, {"rmoustache", "\xe2\x8e\xb1"}, {"rnmid", "\xe2\xab\xae"},
    {"roang", "\xe2\x9f\xad"}, {"roarr", "\xe2\x87\xbe"}, {"robrk", "\xe2\x9f\xa7"}, {"ropar", "\xe2\xa6\x86"},
    {"ropf", "\xf0\x9d\x95\xa3"}, {"roplus", "\xe2\xa8\xae"}, {"rotimes", "\xe2\xa8\xb5"}, {"rpar", "\x29"},
    {"rpargt", "\xe2\xa6\x94"}, {"rppolint", "\xe2\xa8\x92"}, {"rrarr", "\xe2\x87\x89"}, {"rsaquo", "\xe2\x80\xba"},
    {"rscr", "\xf0\x9d\x93\x87"}, {"rsh", "\xe2\x86\xb1"}, {"rsqb", "\x5d"}, {"rsquo", "\xe2\x80\x99"},
    {"rsquor", "\xe2\x80\x99"}, {"rthree", "\xe2\x8b\x8c"}, {"rtimes", "\xe2\x8b\x8a"}, {"rtri", "\xe2\x96\xb9"},
    {"rtrie", "\xe2\x8a\xb5"}, {"rtrif", "\xe2\x96\xb8"}, {"rtriltri", "\xe2\xa7\x8e"}, {"ruluhar", "\xe2\xa5\xa8"},
    {"rx", "\xe2\x84\x9e"}, {"sacute", "\xc5\x9b"}, {"sbquo", "\xe2\x80\x9a"}, {"sc", "\xe2\x89\xbb"},
    {"scE", "\xe2\xaa\xb4"}, {"scap", "\xe2\xaa\xb8"}, {"scaron", "\xc5\xa1"}, {"sccue", "\xe2\x89\xbd"},
    {"sce", "\xe2\xaa\xb0"}, {"scedil", "\xc5\x9f"}, {"scirc", "\xc5\x9d"}, {"scnE", "\xe2\xaa\xb6"},
    {"scnap", "\xe2\xaa\xba"}, {"scnsim", "\xe2\x8b\xa9"}, {"scpolint", "\xe2\xa8\x93"}, {"scsim", "\xe2\x89\xbf"},
    {"scy", "\xd1\x81"}, {"sdot", "\xe2\x8b\x85"}, {"sdotb", "\xe2\x8a\xa1"}, {"sdote", "\xe2\xa9\xa6"},
    {"seArr", "\xe2\x87\x98"}, {"searhk", "\xe2\xa4\xa5"}, {"searr", "\xe2\x86\x98"}, {"searrow", "\xe2\x86\x98"},
    {"sect", "\xc2\xa7"}, {"semi", "\x3b"}, {"seswar", "\xe2\xa4\xa9"}, {"setminus", "\xe2\x88\x96"},
    {"setmn", "\xe2\x88\x96"}, {"sext", "\xe2\x9c\xb6"}, {"sfr", "\xf0\x9d\x94\xb0"}, {"sfrown", "\xe2\x8c\xa2"},
    {"sharp", "\xe2\x99\xaf"}, {"shchcy", "\xd1\x89"}, {"shcy", "\xd1\x88"}, {"shortmid", "\xe2\x88\xa3"},
    {"shortparallel", "\xe2\x88\xa5"}, {"shy", "\xc2\xad"}, {"sigma", "\xcf\x83"}, {"sigmaf", "\xcf\x82"},
    {"sigmav", "\xcf\x82"}, {"sim", "\xe2\x88\xbc"}, {"simdot", "\xe2\xa9\xaa"}, {"sime", "\xe2\x89\x83"},
    {"simeq", "\xe2\x89\x83"}, {"simg", "\xe2\xaa\x9e"}, {"simgE", "\xe2\xaa\xa0"}, {"siml", "\xe2\xaa\x9d"},
    {"simlE", "\xe2\xaa\x9f"}, {"simne", "\xe2\x89\x86"}, {"simplus", "\xe2\xa8\xa4"}, {"simrarr", "\xe2\xa5\xb2"},
    {"slarr", "\xe2\x86\x90"}, {"smallsetminus", "\xe2\x88\x96"}, {"smashp", "\xe2\xa8\xb3"}, {"smeparsl", "\xe2\xa7\xa4"},
    {"smid", "\xe2\x88\xa3"}, {"smile", "\xe2\x8c\xa3"}, {"smt", "\xe2\xaa\xaa"}, {"smte", "\xe2\xaa\xac"},
    {"smtes", "\xe2\xaa\xac\xef\xb8\x80"}, {"softcy", "\xd1\x8c"}, {"sol", "\x2f"}, {"solb", "\xe2\xa7\x84"},
    {"solbar", "\xe2\x8c\xbf"}, {"sopf", "\xf0\x9d\x95\xa4"}, {"spades", "\xe2\x99\xa0"}, {"spadesuit", "\xe2\x99\xa0"},
    {"spar", "\xe2\x88\xa5"}, {"sqcap", "\xe2\x8a\x93"}, {"sqcaps", "\xe2\x8a\x93\xef\xb8\x80"}, {"sqcup", "\xe2\x8a\x94"},
    {"sqcups", "\xe2\x8a\x94\xef\xb8\x80"}, {"sqsub", "\xe2\x8a\x8f"}, {"sqsube", "\xe2\x8a\x91"}, {"sqsubset", "\xe2\x8a\x8f"},
    {"sqsubseteq", "\xe2\x8a\x91"}, {"sqsup", "\xe2\x8a\x90"}, {"sqsupe", "\xe2\x8a\x92"}, {"sqsupset", "\xe2\x8a\x90"},
    {"sqsupseteq", "\xe2\x8a\x92"}, {"squ", "\xe2\x96\xa1"}, {"square", "\xe2\x96\xa1"}, {"squarf", "\xe2\x96\xaa"},
    {"squf", "\xe2\x96\xaa"}, {"srarr", "\xe2\x86\x92"}, {"sscr", "\xf0\x9d\x93\x88"}, {"ssetmn", "\xe2\x88\x96"},
    {"ssmile", "\xe2\x8c\xa3"}, {"sstarf", "\xe2\x8b\x86"}, {"star", "\xe2\x98\x86"}, {"starf", "\xe2\x98\x85"},
    {"straightepsilon", "\xcf\xb5"}, {"straightphi", "\xcf\x95"}, {"strns", "\xc2\xaf"}, {"sub", "\xe2\x8a\x82"},
    {"subE", "\xe2\xab\x85"}, {"subdot", "\xe2\xaa\xbd"}, {"sube", "\xe2\x8a\x86"}, {"subedot", "\xe2\xab\x83"},
    {"submult", "\xe2\xab\x81"}, {"subnE", "\xe2\xab\x8b"}, {"subne", "\xe2\x8a\x8a"}, {"subplus", "\xe2\xaa\xbf"},
    {"subrarr", "\xe2\xa5\xb9"}, {"subset", "\xe2\x8a\x82"}, {"subseteq", "\xe2\x8a\x86"}, {"subseteqq", "\xe2\xab\x85"},
    {"subsetneq", "\xe2\x8a\x8a"}, {"subsetneqq", "\xe2\xab\x8b"}, {"subsim", "\xe2\xab\x87"}, {"subsub", "\xe2\xab\x95"},
    {"subsup", "\xe2\xab\x93"}, {"succ", "\xe2\x89\xbb"}, {"succapprox", "\xe2\xaa\xb8"}, {"succcurlyeq", "\xe2\x89\xbd"},
    {"succeq", "\xe2\xaa\xb0"}, {"succnapprox", "\xe2\xaa\xba"}, {"succneqq", "\xe2\xaa\xb6"}, {"succnsim", "\xe2\x8b\xa9"},
    {"succsim", "\xe2\x89\xbf"}, {"sum", "\xe2\x88\x91"}, {"sung", "\xe2\x99\xaa"}, {"sup", "\xe2\x8a\x83"},
    {"sup1", "\xc2\xb9"}, {"sup2", "\xc2\xb2"}, {"sup3", "\xc2\xb3"}, {"supE", "\xe2\xab\x86"},
    {"supdot", "\xe2\xaa\xbe"}, {"supdsub", "\xe2\xab\x98"}, {"supe", "\xe2\x8a\x87"}, {"supedot", "\xe2\xab\x84"},
    {"suphsol", "\xe2\x9f\x89"}, {"suphsub", "\xe2\xab\x97"}, {"suplarr", "\xe2\xa5\xbb"}, {"supmult", "\xe2\xab\x82"},
    {"supnE", "\xe2\xab\x8c"}, {"supne", "\xe2\x8a\x8b"}, {"supplus", "\xe2\xab\x80"}, {"supset", "\xe2\x8a\x83"},
    {"supseteq", "\xe2\x8a\x87"}, {"supseteqq", "\xe2\xab\x86"}, {"supsetneq", "\xe2\x8a\x8b"}, {"supsetneqq", "\xe2\xab\x8c"},
    {"supsim", "\xe2\xab\x88"}, {"supsub", "\xe2\xab\x94"}, {"supsup", "\xe2\xab\x96"}, {"swArr", "\xe2\x87\x99"},
    {"swarhk", "\xe2\xa4\xa6"}, {"swarr", "\xe2\x86\x99"}, {"swarrow", "\xe2\x86\x99"}, {"swnwar", "\xe2\xa4\xaa"},
    {"szlig", "\xc3\x9f"}, {"target", "\xe2\x8c\x96"}, {"tau", "\xcf\x84"}, {"tbrk", "\xe2\x8e\xb4"},
    {"tcaron", "\xc5\xa5"}, {"tcedil", "\xc5\xa3"}, {"tcy", "\xd1\x82"}, {"tdot", "\xe2\x83\x9b"},
    {"telrec", "\xe2\x8c\x95"}, {"tfr", "\xf0\x9d\x94\xb1"}, {"there4", "\xe2\x88\xb4"}, {"therefore", "\xe2\x88\xb4"},
    {"theta", "\xce\xb8"}, {"thetasym", "\xcf\x91"}, {"thetav", "\xcf\x91"}, {"thickapprox", "\xe2\x89\x88"},
    {"thicksim", "\xe2\x88\xbc"}, {"thinsp", "\xe2\x80\x89"}, {"thkap", "\xe2\x89\x88"}, {"thksim", "\xe2\x88\xbc"},
    {"thorn", "\xc3\xbe"}, {"tilde", "\xcb\x9c"}, {"times", "\xc3\x97"}, {"timesb", "\xe2\x8a\xa0"},
    {"timesbar", "\xe2\xa8\xb1"}, {"timesd", "\xe2\xa8\xb0"}, {"tint", "\xe2\x88\xad"}, {"toea", "\xe2\xa4\xa8"},
    {"top", "\xe2\x8a\xa4"}, {"topbot", "\xe2\x8c\xb6"}, {"topcir", "\xe2\xab\xb1"}, {"topf", "\xf0\x9d\x95\xa5"},
    {"topfork", "\xe2\xab\x9a"}, {"tosa", "\xe2\xa4\xa9"}, {"tprime", "\xe2\x80\xb4"}, {"trade", "\xe2\x84\xa2"},
    {"triangle", "\xe2\x96\xb5"}, {"triangledown", "\xe2\x96\xbf"}, {"triangleleft", "\xe2\x97\x83"}, {"trianglelefteq", "\xe2\x8a\xb4"},
    {"triangleq", "\xe2\x89\x9c"}, {"triangleright", "\xe2\x96\xb9"}, {"trianglerighteq", "\xe2\x8a\xb5"}, {"tridot", "\xe2\x97\xac"},
    {"trie", "\xe2\x89\x9c"}, {"triminus", "\xe2\xa8\xba"}, {"triplus", "\xe2\xa8\xb9"}, {"trisb", "\xe2\xa7\x8d"},
    {"tritime", "\xe2\xa8\xbb"}, {"trpezium", "\xe2\x8f\xa2"}, {"tscr", "\xf0\x9d\x93\x89"}, {"tscy", "\xd1\x86"},
    {"tshcy", "\xd1\x9b"}, {"tstrok", "\xc5\xa7"}, {"twixt", "\xe2\x89\xac"}, {"twoheadleftarrow", "\xe2\x86\x9e"},
    {"twoheadrightarrow", "\xe2\x86\xa0"}, {"uArr", "\xe2\x87\x91"}, {"uHar", "\xe2\xa5\xa3"}, {"uacute", "\xc3\xba"},
    {"uarr", "\xe2\x86\x91"}, {"ubrcy", "\xd1\x9e"}, {"ubreve", "\xc5\xad"}, {"ucirc", "\xc3\xbb"},
    {"ucy", "\xd1\x83"}, {"udarr", "\xe2\x87\x85"}, {"udblac", "\xc5\xb1"}, {"udhar", "\xe2\xa5\xae"},
    {"ufisht", "\xe2\xa5\xbe"}, {"ufr", "\xf0\x9d\x94\xb2"}, {"ugrave", "\xc3\xb9"}, {"uharl", "\xe2\x86\xbf"},
    {"uharr", "\xe2\x86\xbe"}, {"uhblk", "\xe2\x96\x80"}, {"ulcorn", "\xe2\x8c\x9c"}, {"ulcorner", "\xe2\x8c\x9c"},
    {"ulcrop", "\xe2\x8c\x8f"}, {"ultri", "\xe2\x97\xb8"}, {"umacr", "\xc5\xab"}, {"uml", "\xc2\xa8"},
    {"uogon", "\xc5\xb3"}, {"uopf", "\xf0\x9d\x95\xa6"}, {"uparrow", "\xe2\x86\x91"}, {"updownarrow", "\xe2\x86\x95"},
    {"upharpoonleft", "\xe2\x86\xbf"}, {"upharpoonright", "\xe2\x86\xbe"}, {"uplus", "\xe2\x8a\x8e"}, {"upsi", "\xcf\x85"},
    {"upsih", "\xcf\x92"}, {"upsilon", "\xcf\x85"}, {"upuparrows", "\xe2\x87\x88"}, {"urcorn", "\xe2\x8c\x9d"},
    {"urcorner", "\xe2\x8c\x9d"}, {"urcrop", "\xe2\x8c\x8e"}, {"uring", "\xc5\xaf"}, {"urtri", "\xe2\x97\xb9"},
    {"uscr", "\xf0\x9d\x93\x8a"}, {"utdot", "\xe2\x8b\xb0"}, {"utilde", "\xc5\xa9"}, {"utri", "\xe2\x96\xb5"},
    {"utrif", "\xe2\x96\xb4"}, {"uuarr", "\xe2\x87\x88"}, {"uuml", "\xc3\xbc"}, {"uwangle", "\xe2\xa6\xa7"},
    {"vArr", "\xe2\x87\x95"}, {"vBar", "\xe2\xab\xa8"}, {"vBarv", "\xe2\xab\xa9"}, {"vDash", "\xe2\x8a\xa8"},
    {"vangrt", "\xe2\xa6\x9c"}, {"varepsilon", "\xcf\xb5"}, {"varkappa", "\xcf\xb0"}, {"varnothing", "\xe2\x88\x85"},
    {"varphi", "\xcf\x95"}, {"varpi", "\xcf\x96"}, {"varpropto", "\xe2\x88\x9d"}, {"varr", "\xe2\x86\x95"},
    {"varrho", "\xcf\xb1"}, {"varsigma", "\xcf\x82"}, {"varsubsetneq", "\xe2\x8a\x8a\xef\xb8\x80"}, {"varsubsetneqq", "\xe2\xab\x8b\xef\xb8\x80"},
    {"varsupsetneq", "\xe2\x8a\x8b\xef\xb8\x80"}, {"varsupsetneqq", "\xe2\xab\x8c\xef\xb8\x80"}, {"vartheta", "\xcf\x91"}, {"vartriangleleft", "\xe2\x8a\xb2"},
    {"vartriangleright", "\xe2\x8a\xb3"}, {"vcy", "\xd0\xb2"}, {"vdash", "\xe2\x8a\xa2"}, {"vee", "\xe2\x88\xa8"},
    {"veebar", "\xe2\x8a\xbb"}, {"veeeq", "\xe2\x89\x9a"}, {"vellip", "\xe2\x8b\xae"}, {"verbar", "\x7c"},
    {"vert", "\x7c"}, {"vfr", "\xf0\x9d\x94\xb3"}, {"vltri", "\xe2\x8a\xb2"}, {"vnsub", "\xe2\x8a\x82\xe2\x83\x92"},
    {"vnsup", "\xe2\x8a\x83\xe2\x83\x92"}, {"vopf", "\xf0\x9d\x95\xa7"}, {"vprop", "\xe2\x88\x9d"}, {"vrtri", "\xe2\x8a\xb3"},
    {"vscr", "\xf0\x9d\x93\x8b"}, {"vsubnE", "\xe2\xab\x8b\xef\xb8\x80"}, {"vsubne", "\xe2\x8a\x8a\xef\xb8\x80"}, {"vsupnE", "\xe2\xab\x8c\xef\xb8\x80"},
    {"vsupne", "\xe2\x8a\x8b\xef\xb8\x80"}, {"vzigzag", "\xe2\xa6\x9a"}, {"wcirc", "\xc5\xb5"}, {"wedbar", "\xe2\xa9\x9f"},
    {"wedge", "\xe2\x88\xa7"}, {"wedgeq", "\xe2\x89\x99"}, {"weierp", "\xe2\x84\x98"}, {"wfr", "\xf0\x9d\x94\xb4"},
    {"wopf", "\xf0\x9d\x95\xa8"}, {"wp", "\xe2\x84\x98"}, {"wr", "\xe2\x89\x80"}, {"wreath", "\xe2\x89\x80"},
    {"wscr", "\xf0\x9d\x93\x8c"}, {"xcap", "\xe2\x8b\x82"}, {"xcirc", "\xe2\x97\xaf"}, {"xcup", "\xe2\x8b\x83"},
    {"xdtri", "\xe2\x96\xbd"}, {"xfr", "\xf0\x9d\x94\xb5"}, {"xhArr", "\xe2\x9f\xba"}, {"xharr", "\xe2\x9f\xb7"},
    {"xi", "\xce\xbe"}, {"xlArr", "\xe2\x9f\xb8"}, {"xlarr", "\xe2\x9f\xb5"}, {"xmap", "\xe2\x9f\xbc"},
    {"xnis", "\xe2\x8b\xbb"}, {"xodot", "\xe2\xa8\x80"}, {"xopf", "\xf0\x9d\x95\xa9"}, {"xoplus", "\xe2\xa8\x81"},
    {"xotime", "\xe2\xa8\x82"}, {"xrArr", "\xe2\x9f\xb9"}, {"xrarr", "\xe2\x9f\xb6"}, {"xscr", "\xf0\x9d\x93\x8d"},
    {"xsqcup", "\xe2\xa8\x86"}, {"xuplus", "\xe2\xa8\x84"}, {"xutri", "\xe2\x96\xb3"}, {"xvee", "\xe2\x8b\x81"},
    {"xwedge", "\xe2\x8b\x80"}, {"yacute", "\xc3\xbd"}, {"yacy", "\xd1\x8f"}, {"ycirc", "\xc5\xb7"},
    {"ycy", "\xd1\x8b"}, {"yen", "\xc2\xa5"}, {"yfr", "\xf0\x9d\x94\xb6"}, {"yicy", "\xd1\x97"},
    {"yopf", "\xf0\x9d\x95\xaa"}, {"yscr", "\xf0\x9d\x93\x8e"}, {"yucy", "\xd1\x8e"}, {"yuml", "\xc3\xbf"},
    {"zacute", "\xc5\xba"}, {"zcaron", "\xc5\xbe"}, {"zcy", "\xd0\xb7"}, {"zdot", "\xc5\xbc"},
    {"zeetrf", "\xe2\x84\xa8"}, {"zeta", "\xce\xb6"}, {"zfr", "\xf0\x9d\x94\xb7"}, {"zhcy", "\xd0\xb6"},
    {"zigrarr", "\xe2\x87\x9d"}, {"zopf", "\xf0\x9d\x95\xab"}, {"zscr", "\xf0\x9d\x93\x8f"}, {"zwj", "\xe2\x80\x8d"},
    {"zwnj", "\xe2\x80\x8c"},
};

static const int kZeEntityCount = (int)(sizeof(kZeEntities) / sizeof(kZeEntities[0]));

inline bool IsSpaceCh(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

inline bool IsPunctCh(char c) {
    unsigned char u = (unsigned char)c;
    if (u >= 128) return false;
    return std::ispunct(u) != 0;
}

uint32_t DecodeUtf8At(const std::string& s, size_t i, size_t& len) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) {
        len = 1;
        return c;
    }
    int n = 0;
    uint32_t cp = 0;
    if ((c & 0xE0) == 0xC0) {
        n = 2;
        cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        n = 3;
        cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        n = 4;
        cp = c & 0x07;
    } else {
        len = 1;
        return c;
    }
    if (i + (size_t)n > s.size()) {
        len = 1;
        return c;
    }
    for (int k = 1; k < n; ++k) {
        unsigned char cc = (unsigned char)s[i + (size_t)k];
        if ((cc & 0xC0) != 0x80) {
            len = 1;
            return c;
        }
        cp = (cp << 6) | (cc & 0x3F);
    }
    len = (size_t)n;
    return cp;
}

uint32_t DecodeUtf8Before(const std::string& s, size_t i, size_t& len) {
    if (i == 0) {
        len = 0;
        return 0;
    }
    size_t j = i - 1;
    size_t back = 0;
    while (j > 0 && back < 3 && ((unsigned char)s[j] & 0xC0) == 0x80) {
        --j;
        ++back;
    }
    return DecodeUtf8At(s, j, len);
}

void AppendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

bool IsUnicodeSpace(uint32_t cp) {
    if (cp == 0x20 || (cp >= 0x09 && cp <= 0x0D)) return true;
    if (cp == 0xA0 || cp == 0x1680) return true;
    if (cp >= 0x2000 && cp <= 0x200A) return true;
    if (cp == 0x2028 || cp == 0x2029 || cp == 0x202F || cp == 0x205F) return true;
    return cp == 0x3000;
}

bool IsUnicodePunct(uint32_t cp) {
    if (cp < 0x80) return std::ispunct((int)cp) != 0;
    if (cp >= 0x00A1 && cp <= 0x00BF) return cp != 0x00A0 && cp != 0x00AD;
    if (cp >= 0x2010 && cp <= 0x2027) return true;
    if (cp >= 0x2030 && cp <= 0x205E) return true;
    if (cp >= 0x20A0 && cp <= 0x20BF) return true;
    if (cp >= 0x2100 && cp <= 0x214F) return true;
    if (cp >= 0x2190 && cp <= 0x23FF) return true;
    if (cp >= 0x2500 && cp <= 0x27BF) return true;
    if (cp >= 0x2E00 && cp <= 0x2E7F) return true;
    if (cp >= 0x3001 && cp <= 0x303F) return true;
    if (cp >= 0xFE10 && cp <= 0xFE6F) return true;
    if (cp >= 0xFF01 && cp <= 0xFF65) return true;
    return false;
}

bool SpaceBeforeAt(const std::string& t, size_t i) {
    if (i == 0) return true;
    size_t len = 0;
    return IsUnicodeSpace(DecodeUtf8Before(t, i, len));
}

bool PunctBeforeAt(const std::string& t, size_t i) {
    if (i == 0) return false;
    size_t len = 0;
    return IsUnicodePunct(DecodeUtf8Before(t, i, len));
}

bool SpaceAfterAt(const std::string& t, size_t i) {
    if (i >= t.size()) return true;
    size_t len = 0;
    return IsUnicodeSpace(DecodeUtf8At(t, i, len));
}

bool PunctAfterAt(const std::string& t, size_t i) {
    if (i >= t.size()) return false;
    size_t len = 0;
    return IsUnicodePunct(DecodeUtf8At(t, i, len));
}

uint32_t FoldCodepoint(uint32_t cp) {
    if (cp < 0x80) return (cp >= 'A' && cp <= 'Z') ? cp + 32 : cp;
    if (cp >= 0x00C0 && cp <= 0x00DE && cp != 0x00D7) return cp + 32;
    if (cp == 0x0130) return 0x0069;
    if (cp >= 0x0100 && cp <= 0x017F && cp != 0x0131) {
        return (cp % 2 == 0) ? cp + 1 : cp;
    }
    if (cp >= 0x0391 && cp <= 0x03AB && cp != 0x03A2) return cp + 32;
    if (cp >= 0x0410 && cp <= 0x042F) return cp + 32;
    if (cp >= 0x0400 && cp <= 0x040F) return cp + 80;
    return cp;
}

struct Indent {
    size_t cols = 0;
    size_t bytes = 0;
};

Indent MeasureIndent(const std::string& s) {
    Indent r;
    size_t col = 0, i = 0, n = s.size();
    while (i < n) {
        if (s[i] == ' ') {
            col++;
            i++;
        } else if (s[i] == '\t') {
            col += 4 - (col % 4);
            i++;
        } else {
            break;
        }
    }
    r.cols = col;
    r.bytes = i;
    return r;
}

std::string StripCols(const std::string& s, size_t cols, size_t startCol = 0) {
    size_t target = startCol + cols;
    size_t col = startCol, i = 0, n = s.size();
    std::string out;
    bool clipped = false;
    while (i < n) {
        char c = s[i];
        size_t add;
        if (c == ' ') add = 1;
        else if (c == '\t') add = 4 - (col % 4);
        else break;
        if (!clipped && col + add <= target) {
            col += add;
            i++;
            continue;
        }
        size_t keep = add;
        if (!clipped && col + add > target) {
            keep = col + add - target;
            clipped = true;
        }
        out.append(keep, ' ');
        col += add;
        i++;
    }
    out.append(s, i, n - i);
    return out;
}

bool IsBlank(const std::string& s) {
    for (char c : s) {
        if (c != ' ' && c != '\t') return false;
    }
    return true;
}

std::string TrimStr(const std::string& s) {
    size_t b = s.find_first_not_of(" \t");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t");
    return s.substr(b, e - b + 1);
}

std::string RTrimStr(const std::string& s) {
    size_t e = s.find_last_not_of(" \t");
    if (e == std::string::npos) return "";
    return s.substr(0, e + 1);
}

std::vector<std::string> SplitLines(const std::string& text) {
    std::vector<std::string> lines;
    size_t start = 0, i = 0, n = text.size();
    size_t approx = 1;
    for (size_t k = text.find('\n'); k != std::string::npos; k = text.find('\n', k + 1)) approx++;
    lines.reserve(approx);
    while (i < n) {
        if (text[i] == '\r' || text[i] == '\n') {
            lines.push_back(text.substr(start, i - start));
            if (text[i] == '\r' && i + 1 < n && text[i + 1] == '\n') i++;
            i++;
            start = i;
        } else {
            i++;
        }
    }
    if (start < n) lines.push_back(text.substr(start));
    return lines;
}

std::string EscapeText(const std::string& text) {
    static const char kEsc[] = { '&', '<', '>', '"', 0 };
    if (text.find_first_of(kEsc) == std::string::npos) return text;
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c; break;
        }
    }
    return out;
}

struct MDNodePool {
    std::vector<char*> chunks;
    char* cur = nullptr;
    size_t left = 0;

    void* alloc(size_t n) {
        if (n > left) {
            size_t cap = n > (1u << 20) ? n : (1u << 20);
            char* p = static_cast<char*>(::operator new(cap));
            chunks.push_back(p);
            cur = p;
            left = cap;
        }
        void* r = cur;
        cur += n;
        left -= n;
        return r;
    }
    ~MDNodePool() {
        for (char* p : chunks) ::operator delete(p);
    }
};

template <class T>
struct MDPoolAlloc {
    using value_type = T;
    MDNodePool* pool = nullptr;
    MDPoolAlloc() = default;
    explicit MDPoolAlloc(MDNodePool* p) : pool(p) {}
    template <class U>
    MDPoolAlloc(const MDPoolAlloc<U>& o) : pool(o.pool) {}
    T* allocate(std::size_t n) {
        if (pool) return static_cast<T*>(pool->alloc(n * sizeof(T)));
        return static_cast<T*>(::operator new(n * sizeof(T)));
    }
    void deallocate(T* p, std::size_t) {
        if (!pool) ::operator delete(p);
    }
    template <class U>
    bool operator==(const MDPoolAlloc<U>& o) const {
        return pool == o.pool;
    }
    template <class U>
    bool operator!=(const MDPoolAlloc<U>& o) const {
        return pool != o.pool;
    }
};

struct ITok {
    enum Kind { Text, Atom, SoftBr, HardBr, Delim, Span } k = Text;
    char ch = 0;
    int len = 0;
    bool canOpen = false;
    bool canClose = false;
    uint32_t off = 0;
    uint32_t n = 0;
    std::list<ITok, MDPoolAlloc<ITok>>* kids = nullptr;
};

using ITokAlloc = MDPoolAlloc<ITok>;
using ITokList = std::list<ITok, ITokAlloc>;

void AppendEscaped(std::string& out, const std::string& src, size_t off, size_t n) {
    size_t i = off, end = off + n;
    size_t seg = i;
    while (i < end) {
        char c = src[i];
        if (c == '&' || c == '<' || c == '>' || c == '"') {
            out.append(src, seg, i - seg);
            switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            default: out += "&quot;"; break;
            }
            ++i;
            seg = i;
        } else {
            ++i;
        }
    }
    out.append(src, seg, end - seg);
}

struct InlineCfg {
    const std::map<std::string, MarkdownRef>* refs = nullptr;
    bool allowHtml = true;
    bool strike = true;
    bool softBreakAsBr = false;
    bool autolink = false;
    int maxDepth = 64;
};

struct DelimNode {
    ITokList::iterator it;
    bool active = true;
};

std::string NormalizeLabel(const std::string& label) {
    std::string out;
    out.reserve(label.size());
    bool pendingSpace = false;
    size_t i = 0;
    while (i < label.size()) {
        size_t len = 0;
        uint32_t cp = DecodeUtf8At(label, i, len);
        i += len;
        if (IsUnicodeSpace(cp)) {
            pendingSpace = !out.empty();
            continue;
        }
        if (pendingSpace) {
            out += ' ';
            pendingSpace = false;
        }
        AppendUtf8(out, FoldCodepoint(cp));
    }
    return out;
}

std::string Unescape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size() && IsPunctCh(s[i + 1])) {
            out += s[i + 1];
            i++;
        } else {
            out += s[i];
        }
    }
    return out;
}

size_t MatchEntity(const std::string& t, size_t i) {

    size_t n = t.size();
    if (i >= n || t[i] != '&') return std::string::npos;
    size_t j = i + 1;
    if (j < n && t[j] == '#') {
        j++;
        bool hex = false;
        if (j < n && (t[j] == 'x' || t[j] == 'X')) {
            hex = true;
            j++;
        }
        size_t digitsStart = j;
        while (j < n && (hex ? std::isxdigit((unsigned char)t[j]) : std::isdigit((unsigned char)t[j]))) j++;
        if (j == digitsStart || j - digitsStart > 8) return std::string::npos;
        if (j < n && t[j] == ';') return j + 1;
        return std::string::npos;
    }
    size_t start = j;
    if (j < n && std::isalpha((unsigned char)t[j])) {
        j++;
        while (j < n && (std::isalnum((unsigned char)t[j]))) j++;
        if (j < n && t[j] == ';' && j - start <= 31) return j + 1;
    }
    return std::string::npos;
}

bool LookupEntity(const std::string& name, std::string& utf8) {
    int lo = 0, hi = kZeEntityCount - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int cmp = std::strcmp(name.c_str(), kZeEntities[mid].name);
        if (cmp == 0) {
            utf8 = kZeEntities[mid].utf8;
            return true;
        }
        if (cmp < 0) hi = mid - 1;
        else lo = mid + 1;
    }
    return false;
}

size_t DecodeEntityAt(const std::string& t, size_t i, std::string& decoded) {
    size_t end = MatchEntity(t, i);
    if (end == std::string::npos) return 0;
    std::string body = t.substr(i + 1, end - i - 2);
    if (!body.empty() && body[0] == '#') {
        bool hex = body.size() > 1 && (body[1] == 'x' || body[1] == 'X');
        std::string digits = body.substr(hex ? 2 : 1);
        uint32_t cp = 0;
        for (char c : digits) {
            int d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else return 0;
            cp = cp * (hex ? 16u : 10u) + (uint32_t)d;
            if (cp > 0x10FFFF) return 0;
        }

        if (cp == 0 || (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) cp = 0xFFFD;
        decoded.clear();
        AppendUtf8(decoded, cp);
        return end - i;
    }
    std::string utf8;
    if (!LookupEntity(body, utf8)) return 0;
    decoded = utf8;
    return end - i;
}

std::string DecodeEntities(const std::string& s) {
    if (s.find('&') == std::string::npos) return s;
    std::string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == '&') {
            std::string dec;
            size_t used = DecodeEntityAt(s, i, dec);
            if (used) {
                out += dec;
                i += used;
                continue;
            }
        }
        out += s[i++];
    }
    return out;
}

bool IsUriAutolink(const std::string& s) {
    size_t p = s.find(':');
    if (p == std::string::npos || p < 2 || p > 32) return false;
    if (!std::isalpha((unsigned char)s[0])) return false;
    for (size_t i = 1; i < p; ++i) {
        char c = s[i];
        if (!(std::isalnum((unsigned char)c) || c == '+' || c == '.' || c == '-')) return false;
    }
    for (size_t i = p + 1; i < s.size(); ++i) {
        char c = s[i];
        if (IsSpaceCh(c) || c == '<' || c == '>') return false;
    }
    return p + 1 < s.size();
}

bool IsEmailAutolink(const std::string& s) {
    size_t at = s.find('@');
    if (at == std::string::npos || at == 0 || at + 1 >= s.size()) return false;
    for (size_t i = 0; i < at; ++i) {
        char c = s[i];
        if (!(std::isalnum((unsigned char)c) || c == '.' || c == '+' || c == '-' || c == '_')) return false;
    }
    std::string host = s.substr(at + 1);
    if (host.empty()) return false;
    for (char c : host) {
        if (!(std::isalnum((unsigned char)c) || c == '.' || c == '-')) return false;
    }
    return host.find('.') != std::string::npos || true;
}

struct AutolinkCharTable {
    unsigned char path[256] = {};
    unsigned char local[256] = {};
    unsigned char host[256] = {};
    AutolinkCharTable() {
        for (int c = '0'; c <= '9'; ++c) path[c] = local[c] = host[c] = 1;
        for (int c = 'a'; c <= 'z'; ++c) path[c] = local[c] = host[c] = 1;
        for (int c = 'A'; c <= 'Z'; ++c) path[c] = local[c] = host[c] = 1;
        host[(unsigned char)'-'] = 1;
        host[(unsigned char)'_'] = 1;
        local[(unsigned char)'.'] = local[(unsigned char)'_'] = 1;
        local[(unsigned char)'+'] = local[(unsigned char)'-'] = 1;
        const char* extra = "._~:/?#@!$&'()*+,;=%-";
        for (const char* q = extra; *q; ++q) path[(unsigned char)*q] = 1;
    }
};
const AutolinkCharTable kAutoCh;

inline bool IsAutolinkPathCh(char c) { return kAutoCh.path[(unsigned char)c] != 0; }
inline bool IsAutolinkHostCh(char c) { return kAutoCh.host[(unsigned char)c] != 0; }
inline bool IsAutolinkLocalCh(char c) { return kAutoCh.local[(unsigned char)c] != 0; }

inline bool IsAutolinkBoundary(const std::string& t, size_t pos) {
    if (pos == 0) return true;
    char c = t[pos - 1];
    return IsSpaceCh(c) || c == '*' || c == '_' || c == '~' || c == '(';
}

inline bool IsAutolinkHardStop(char c) {
    return c == '<' || c == '>' || c == '"' || c == '`' || c == '[' || c == ']' || c == '\\';
}

size_t ScanAutolinkHost(const std::string& t, size_t p, size_t minLast = 2) {
    size_t n = t.size();
    int dots = 0;
    size_t lastLen = 0;
    while (p < n) {
        size_t s = p;
        while (p < n && IsAutolinkHostCh(t[p]) && t[p] != '.') p++;
        size_t labLen = p - s;
        if (labLen == 0) break;

        if (!std::isalnum((unsigned char)t[s]) || !std::isalnum((unsigned char)t[p - 1])) return 0;
        lastLen = labLen;
        if (p < n && t[p] == '.') {
            ++dots;
            ++p;
            continue;
        }
        break;
    }
    if (dots < 1 || lastLen < minLast) return 0;
    return p;
}

inline bool SchemeIsHttp(const std::string& t, size_t pos, size_t& schemeLen) {
    if (t.compare(pos, 7, "http://") == 0) {
        schemeLen = 7;
        return true;
    }
    if (t.compare(pos, 8, "https://") == 0) {
        schemeLen = 8;
        return true;
    }

    if (pos + 7 <= t.size() && (t[pos] | 0x20) == 'h') {
        std::string head = t.substr(pos, 8);
        for (auto& c : head) c = (char)std::tolower((unsigned char)c);
        if (head.compare(0, 7, "http://") == 0) {
            schemeLen = 7;
            return true;
        }
        if (head.compare(0, 8, "https://") == 0) {
            schemeLen = 8;
            return true;
        }
    }
    return false;
}

size_t TrimAutolinkTail(const std::string& t, size_t pos, size_t end) {
    while (end > pos) {
        char c = t[end - 1];
        if (c == '?' || c == '!' || c == '.' || c == ',' || c == ':' || c == '*' || c == '_' ||
            c == '~') {
            --end;
            continue;
        }

        if (c == ')') {
            int open = 0, close = 0;
            for (size_t q = pos; q < end; ++q) {
                if (t[q] == '(') ++open;
                else if (t[q] == ')') ++close;
            }
            if (close > open) {
                --end;
                continue;
            }
        }

        if (c == ';') {
            size_t q = end - 1;
            while (q > pos && std::isalpha((unsigned char)t[q - 1])) --q;
            if (q > pos && q < end - 1 && t[q - 1] == '&') {
                end = q - 1;
                continue;
            }
        }
        break;
    }
    return end;
}

bool TryAutolinkAt(const std::string& t, size_t pos, size_t limit, size_t& end,
                   std::string& html) {
    if (!IsAutolinkBoundary(t, pos)) return false;
    const size_t n = limit;
    bool isEmail = false;
    bool isWww = false;
    size_t hostEnd = 0;
    size_t schemeLen = 0;

    if (pos + 4 <= n && t.compare(pos, 4, "www.") == 0) {
        hostEnd = ScanAutolinkHost(t, pos + 4);
        if (!hostEnd) return false;
        isWww = true;
    } else if (SchemeIsHttp(t, pos, schemeLen) && pos + schemeLen <= n) {
        hostEnd = ScanAutolinkHost(t, pos + schemeLen);
        if (!hostEnd) return false;
    } else {
        size_t p = pos;
        while (p < n && IsAutolinkLocalCh(t[p])) ++p;
        if (p == pos || p >= n || t[p] != '@') return false;
        hostEnd = ScanAutolinkHost(t, p + 1, 1);
        if (!hostEnd) return false;
        isEmail = true;
    }

    size_t e = hostEnd;
    if (!isEmail) {

        while (e < n && IsAutolinkPathCh(t[e])) {
            if (t[e] == '!' && e + 1 < n && t[e + 1] == '[') break;
            ++e;
        }
    }
    e = TrimAutolinkTail(t, pos, e);
    if (e <= pos) return false;

    end = e;
    std::string disp = t.substr(pos, e - pos);
    std::string href;
    if (isEmail) {
        href = "mailto:" + disp;
    } else if (isWww) {
        href = "http://" + disp;
    } else {
        href = disp;
    }

    html = "<a href=\"";
    for (char c : href) {
        switch (c) {
        case '&': html += "&amp;"; break;
        case '"': html += "&quot;"; break;
        case '<': html += "&lt;"; break;
        case '>': html += "&gt;"; break;
        default: html += c; break;
        }
    }
    html += "\">";
    html += EscapeText(disp);
    html += "</a>";
    return true;
}

struct AutolinkCursor {
    size_t www = std::string::npos;
    size_t sch = std::string::npos;
    size_t at = std::string::npos;
    bool ready = false;
};

bool FindAutolink(const std::string& t, size_t from, size_t searchEnd, size_t acceptEnd,
                  AutolinkCursor& cur, size_t& pos, size_t& end, std::string& html) {
    const size_t n = t.size();
    if (!cur.ready) {
        cur.www = t.find("www.", from);
        cur.sch = t.find("://", from);
        cur.at = t.find('@', from);
        cur.ready = true;
    }
    if (cur.www != std::string::npos && cur.www < from) cur.www = t.find("www.", from);
    if (cur.sch != std::string::npos && cur.sch < from) cur.sch = t.find("://", from);
    if (cur.at != std::string::npos && cur.at < from) cur.at = t.find('@', from);

    size_t p = from;
    while (p < searchEnd) {

        if (cur.www != std::string::npos && cur.www < p) cur.www = t.find("www.", p);
        if (cur.sch != std::string::npos && cur.sch < p) cur.sch = t.find("://", p);
        if (cur.at != std::string::npos && cur.at < p) cur.at = t.find('@', p);

        size_t cand = std::string::npos;
        if (cur.www != std::string::npos && cur.www < searchEnd) cand = cur.www;

        if (cur.sch != std::string::npos && cur.sch + 3 <= searchEnd) {
            size_t b = cur.sch;
            while (b > p && std::isalpha((unsigned char)t[b - 1])) --b;
            if (cur.sch - b >= 2) {
                if (cand == std::string::npos || b < cand) cand = b;
            } else {

                cur.sch = t.find("://", cur.sch + 1);
                continue;
            }
        }

        if (cur.at != std::string::npos && cur.at < searchEnd) {
            size_t b = cur.at;
            while (b > p && IsAutolinkLocalCh(t[b - 1])) --b;
            if (b < cur.at) {
                if (cand == std::string::npos || b < cand) cand = b;
            } else {

                cur.at = t.find('@', cur.at + 1);
                continue;
            }
        }

        if (cand == std::string::npos) return false;

        if (cand >= acceptEnd) return false;
        if (TryAutolinkAt(t, cand, n, end, html)) {
            pos = cand;
            return true;
        }
        p = cand + 1;
    }
    return false;
}

bool ScanHtmlTag(const std::string& t, size_t i, size_t& end) {
    size_t n = t.size();
    size_t p = i + 1;
    bool closing = false;
    if (p < n && t[p] == '/') {
        closing = true;
        p++;
    }
    if (p >= n || !std::isalpha((unsigned char)t[p])) return false;
    p++;
    while (p < n && (std::isalnum((unsigned char)t[p]) || t[p] == '-')) p++;

    if (closing) {
        while (p < n && IsSpaceCh(t[p])) p++;
        if (p < n && t[p] == '>') {
            end = p;
            return true;
        }
        return false;
    }

    while (true) {
        size_t wsStart = p;
        while (p < n && IsSpaceCh(t[p])) p++;
        if (p >= n) return false;
        if (t[p] == '>') {
            end = p;
            return true;
        }
        if (t[p] == '/') {
            if (p + 1 < n && t[p + 1] == '>') {
                end = p + 1;
                return true;
            }
            return false;
        }
        if (p == wsStart) return false;
        if (!(std::isalpha((unsigned char)t[p]) || t[p] == '_' || t[p] == ':')) return false;
        p++;
        while (p < n && (std::isalnum((unsigned char)t[p]) || t[p] == '_' || t[p] == '.' ||
                         t[p] == ':' || t[p] == '-'))
            p++;

        size_t q = p;
        while (q < n && IsSpaceCh(t[q])) q++;
        if (q < n && t[q] == '=') {
            q++;
            while (q < n && IsSpaceCh(t[q])) q++;
            if (q >= n) return false;
            char v = t[q];
            if (v == '"' || v == '\'') {
                size_t e = q + 1;
                while (e < n && t[e] != v) e++;
                if (e >= n) return false;
                p = e + 1;
            } else {
                size_t e = q;
                while (e < n && !IsSpaceCh(t[e]) && t[e] != '"' && t[e] != '\'' && t[e] != '=' &&
                       t[e] != '<' && t[e] != '>' && t[e] != '`')
                    e++;
                if (e == q) return false;
                p = e;
            }
        }
    }
}

bool IsInlineHtml(const std::string& t, size_t i, size_t& end) {
    size_t n = t.size();
    if (i >= n || t[i] != '<') return false;

    if (t.compare(i, 4, "<!--") == 0) {

        if (i + 4 < n && t[i + 4] == '>') {
            end = i + 4;
            return true;
        }
        if (i + 5 < n && t[i + 4] == '-' && t[i + 5] == '>') {
            end = i + 5;
            return true;
        }
        size_t p = t.find("-->", i + 4);
        if (p == std::string::npos) return false;

        std::string body = t.substr(i + 4, p - (i + 4));
        if (!body.empty()) {
            if (body[0] == '>') return false;
            if (body.size() >= 2 && body[0] == '-' && body[1] == '>') return false;
            if (body.back() == '-') return false;
        }
        end = p + 2;
        return true;
    }
    if (t.compare(i, 2, "<?") == 0) {
        size_t p = t.find("?>", i + 2);
        if (p == std::string::npos) return false;
        end = p + 1;
        return true;
    }
    if (t.compare(i, 9, "<![CDATA[") == 0) {
        size_t p = t.find("]]>", i + 9);
        if (p == std::string::npos) return false;
        end = p + 2;
        return true;
    }
    if (i + 2 < n && t[i + 1] == '!' && std::isalpha((unsigned char)t[i + 2])) {
        size_t p = t.find('>', i + 2);
        if (p == std::string::npos) return false;
        end = p;
        return true;
    }
    return ScanHtmlTag(t, i, end);
}

struct LinkTarget {
    std::string dest;
    std::string title;
};

bool ParseInlineDest(const std::string& t, size_t pos, size_t& end, LinkTarget& out) {
    const size_t kScanLimit = 2000;
    size_t n = t.size();
    if (pos >= n || t[pos] != '(') return false;
    size_t j = pos + 1;
    while (j < n && (t[j] == ' ' || t[j] == '\t' || t[j] == '\n')) j++;
    size_t dstart = j;
    if (j < n && t[j] == '<') {
        size_t k = j + 1;
        while (k < n && t[k] != '>' && t[k] != '\n' && t[k] != '<') {
            if (k - j > kScanLimit) return false;
            if (t[k] == '\\' && k + 1 < n) k++;
            k++;
        }
        if (k >= n || t[k] != '>') return false;
        out.dest = DecodeEntities(Unescape(t.substr(j + 1, k - j - 1)));
        j = k + 1;
    } else {

        size_t lim = (kScanLimit < n - j) ? j + kScanLimit : n;
        if (std::memchr(t.data() + j, ')', lim - j) == nullptr) return false;
        int depth = 0;
        size_t k = j;
        while (k < n) {
            char c = t[k];
            if (k - j > kScanLimit) return false;
            if (c == '\\' && k + 1 < n) {
                k += 2;
                continue;
            }
            if (c == '(') {
                depth++;
                k++;
                continue;
            }
            if (c == ')') {
                if (depth == 0) break;
                depth--;
                k++;
                continue;
            }
            if ((c == ' ' || c == '\t' || c == '\n') && depth == 0) break;
            k++;
        }
        if (depth != 0) return false;
        out.dest = DecodeEntities(Unescape(t.substr(j, k - j)));
        j = k;
    }
    (void)dstart;
    size_t beforeSpace = j;
    while (j < n && (t[j] == ' ' || t[j] == '\t' || t[j] == '\n')) j++;
    bool hadSpace = j > beforeSpace;

    if (hadSpace && j < n && (t[j] == '"' || t[j] == '\'' || t[j] == '(')) {
        char q = t[j];
        char eq = (q == '(') ? ')' : q;
        size_t k = j + 1;
        while (k < n && t[k] != eq) {
            if (k - j > kScanLimit) return false;
            if (t[k] == '\\' && k + 1 < n) k++;
            k++;
        }
        if (k < n) {
            out.title = DecodeEntities(Unescape(t.substr(j + 1, k - j - 1)));
            j = k + 1;
        }
    }
    while (j < n && (t[j] == ' ' || t[j] == '\t' || t[j] == '\n')) j++;
    if (j >= n || t[j] != ')') return false;
    end = j + 1;
    return true;
}

std::string BuildLinkHtml(bool isImage, const std::string& dest, const std::string& title,
                          const std::string& label, const InlineCfg& cfg, int depth,
                          std::string (*renderInline)(const std::string&, const InlineCfg&, int));

std::string RenderInlineImpl(const std::string& text, const InlineCfg& cfg, int depth);

std::string NormalizeUri(const std::string& src) {
    static const char* kSafe = "-_.+!*(),%#@?=;:/&$'~";
    std::string out;
    out.reserve(src.size() + 16);
    static const char* kHex = "0123456789ABCDEF";
    for (unsigned char c : src) {
        bool safe = false;
        if (c != 0 && c < 0x80) {
            if (std::isalnum(c)) safe = true;
            else if (std::strchr(kSafe, (int)c) != nullptr) safe = true;
        }
        if (safe) {
            if (c == '&') out += "&amp;";
            else out += (char)c;
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 0x0F];
        }
    }
    return out;
}

std::string InlineToPlainText(const std::string& html) {
    std::string out;
    out.reserve(html.size());
    size_t i = 0;
    while (i < html.size()) {
        if (html[i] == '<') {
            size_t e = html.find('>', i);
            if (e == std::string::npos) break;

            if (html.compare(i, 4, "<img") == 0) {
                size_t a = html.find("alt=\"", i);
                if (a != std::string::npos && a < e) {
                    a += 5;
                    size_t b = html.find('"', a);
                    if (b != std::string::npos && b <= e) {
                        out += DecodeEntities(html.substr(a, b - a));
                    }
                }
            }
            i = e + 1;
            continue;
        }
        out += html[i++];
    }
    return DecodeEntities(out);
}

std::string BuildLinkHtml(bool isImage, const std::string& dest, const std::string& title,
                          const std::string& label, const InlineCfg& cfg, int depth,
                          std::string (*renderInline)(const std::string&, const InlineCfg&, int)) {
    std::string dattr = NormalizeUri(dest);
    std::string tattr;
    for (char c : title) {
        if (c == '"') tattr += "&quot;";
        else if (c == '&') tattr += "&amp;";
        else if (c == '<') tattr += "&lt;";
        else if (c == '>') tattr += "&gt;";
        else tattr += c;
    }
    std::string html;

    InlineCfg labelCfg = cfg;
    labelCfg.autolink = false;
    if (isImage) {
        std::string alt = InlineToPlainText(renderInline(label, labelCfg, depth + 1));
        html = "<img src=\"" + dattr + "\" alt=\"";
        for (char c : alt) {
            if (c == '"') html += "&quot;";
            else if (c == '&') html += "&amp;";
            else if (c == '<') html += "&lt;";
            else if (c == '>') html += "&gt;";
            else html += c;
        }
        html += "\"";
        if (!title.empty()) html += " title=\"" + tattr + "\"";
        html += ">";
    } else {
        html = "<a href=\"" + dattr + "\"";
        if (!title.empty()) html += " title=\"" + tattr + "\"";
        html += ">";
        html += renderInline(label, labelCfg, depth + 1);
        html += "</a>";
    }
    return html;
}

bool TryParseLinkAt(const std::string& t, size_t labelStart, size_t closeBracket,
                    bool isImage, const InlineCfg& cfg, int depth, size_t& endPos,
                    std::string& html) {
    std::string label = t.substr(labelStart, closeBracket - labelStart);
    size_t n = t.size();

    auto labelHasLink = [&](const std::string& lab) {
        if (isImage) return false;
        if (lab.find('[') == std::string::npos) return false;
        InlineCfg probe = cfg;
        probe.autolink = false;
        return RenderInlineImpl(lab, probe, depth + 1).find("<a ") != std::string::npos;
    };

    if (closeBracket + 1 < n && t[closeBracket + 1] == '(') {
        LinkTarget lt;
        size_t end = 0;
        if (ParseInlineDest(t, closeBracket + 1, end, lt)) {
            if (labelHasLink(label)) return false;
            endPos = end;
            html = BuildLinkHtml(isImage, lt.dest, lt.title, label, cfg, depth, RenderInlineImpl);
            return true;
        }

    }

    std::string refLabel = label;
    size_t after = closeBracket + 1;
    if (after < n && t[after] == '[') {

        size_t k = after + 1;
        while (k < n && t[k] != ']') {
            if (t[k] == '\\' && k + 1 < n) k++;
            k++;
        }
        if (k >= n) return false;
        std::string inside = t.substr(after + 1, k - after - 1);
        if (!inside.empty()) refLabel = inside;
        after = k + 1;
    }
    if (!cfg.refs) return false;
    std::string key = NormalizeLabel(refLabel);
    if (key.empty()) return false;
    auto it = cfg.refs->find(key);
    if (it == cfg.refs->end()) return false;
    if (labelHasLink(label)) return false;
    endPos = after;
    html = BuildLinkHtml(isImage, it->second.dest, it->second.title, label, cfg, depth,
                         RenderInlineImpl);
    return true;
}

std::string RenderInlineImpl(const std::string& t, const InlineCfg& cfg, int depth) {
    if (depth > cfg.maxDepth) return EscapeText(t);

    auto noAutolinkSeed = [&](const std::string& s) {
        if (!cfg.autolink) return true;
        return s.find("://") == std::string::npos && s.find("www.") == std::string::npos &&
               s.find('@') == std::string::npos;
    };

    if (t.find_first_of("*_`~[]!\\<&\n") == std::string::npos && noAutolinkSeed(t))
        return EscapeText(t);

    {
        size_t nl = t.find('\n');
        if (nl != std::string::npos && t.find_first_of("*_`~[]!\\<&") == std::string::npos &&
            noAutolinkSeed(t)) {
            std::string out;
            out.reserve(t.size() + 16);
            size_t pos = 0;
            while (true) {
                size_t e = t.find('\n', pos);
                size_t end = (e == std::string::npos) ? t.size() : e;
                size_t sp = 0;
                while (sp < end - pos && t[end - 1 - sp] == ' ') sp++;
                AppendEscaped(out, t, pos, end - pos - sp);
                if (e == std::string::npos) break;
                if (sp >= 2 || cfg.softBreakAsBr) out += "<br>";
                out += "\n";
                pos = e + 1;
            }
            return out;
        }
    }

    const size_t NPOS = std::string::npos;
    const size_t n = t.size();

    struct Run {
        size_t start;
        size_t len;
    };
    std::vector<Run> runs;
    {
        size_t i = 0;
        while (i < n) {
            if (t[i] == '`') {
                size_t len = 0;
                while (i + len < n && t[i + len] == '`') len++;
                runs.push_back({i, len});
                i += len;
            } else {
                i++;
            }
        }
    }
    std::vector<size_t> nextSame(runs.size(), NPOS);
    {
        std::map<size_t, size_t> last;
        for (size_t k = runs.size(); k-- > 0;) {
            auto it = last.find(runs[k].len);
            if (it != last.end()) nextSame[k] = it->second;
            last[runs[k].len] = k;
        }
    }

    std::vector<uint32_t> brMatch;
    if (t.find('[') != NPOS) {
        brMatch.assign(n, 0xFFFFFFFFu);
            std::vector<size_t> stack;
            size_t i = 0, r = 0;
            while (i < n) {
                char c = t[i];
                if (c == '\\' && i + 1 < n) {
                    i += 2;
                    continue;
                }
                if (c == '`') {
                    while (r < runs.size() && runs[r].start < i) r++;
                    if (r < runs.size() && runs[r].start == i) {
                        if (nextSame[r] != NPOS) {
                            i = runs[nextSame[r]].start + runs[nextSame[r]].len;
                        } else {
                            i += runs[r].len;
                        }
                        continue;
                    }
                    i++;
                    continue;
                }
                if (c == '<') {

                    size_t he = 0;
                    if (IsInlineHtml(t, i, he)) {
                        i = he + 1;
                        continue;
                    }
                    size_t e = i + 1;
                    while (e < n && t[e] != '>' && t[e] != '\n' && t[e] != '<') e++;
                    if (e < n && t[e] == '>') {
                        std::string inner = t.substr(i + 1, e - i - 1);
                        if (IsUriAutolink(inner) || IsEmailAutolink(inner)) {
                            i = e + 1;
                            continue;
                        }
                    }
                }
                if (c == '[') {
                    stack.push_back(i);
                } else if (c == ']' && !stack.empty()) {
                    brMatch[stack.back()] = (uint32_t)i;
                    stack.pop_back();
                }
                i++;
            }
    }

    MDNodePool nodePool;
    ITokList items{ITokAlloc(&nodePool)};
    std::string atomPool;
    std::vector<std::unique_ptr<ITokList>> spanStore;
    std::vector<DelimNode> delims;

    auto pushRange = [&](size_t off, size_t cnt) {
        if (cnt == 0) return;
        if (!items.empty() && items.back().k == ITok::Text &&
            (size_t)items.back().off + items.back().n == off) {
            items.back().n += (uint32_t)cnt;
            return;
        }
        ITok tok;
        tok.k = ITok::Text;
        tok.off = (uint32_t)off;
        tok.n = (uint32_t)cnt;
        items.push_back(std::move(tok));
    };
    auto pushAtom = [&](const std::string& html) {
        ITok tok;
        tok.k = ITok::Atom;
        tok.off = (uint32_t)atomPool.size();
        tok.n = (uint32_t)html.size();
        atomPool += html;
        items.push_back(std::move(tok));
    };
    auto pushEscapedChar = [&](char c) {
        switch (c) {
        case '&': pushAtom("&amp;"); break;
        case '<': pushAtom("&lt;"); break;
        case '>': pushAtom("&gt;"); break;
        case '"': pushAtom("&quot;"); break;
        default: {

            ITok tok;
            tok.k = ITok::Atom;
            tok.off = (uint32_t)atomPool.size();
            tok.n = 1;
            atomPool += c;
            items.push_back(std::move(tok));
            break;
        }
        }
    };

    const char* specials = cfg.strike ? "*_`~[]!\\<&\n" : "*_`[]!\\<&\n";
    size_t i = 0, runCur = 0;
    size_t hardLimit = NPOS;
    size_t specialPos = NPOS;
    bool specialEnd = false;
    size_t e = 0;
    AutolinkCursor alCur;

    while (i < n) {
        char c = t[i];

        if (c == '\\') {
            if (i + 1 < n && t[i + 1] == '\n') {
                ITok tok;
                tok.k = ITok::HardBr;
                items.push_back(std::move(tok));
                i += 2;
                continue;
            }
            if (i + 1 < n && IsPunctCh(t[i + 1])) {
                pushEscapedChar(t[i + 1]);
                i += 2;
                continue;
            }
            pushRange(i, 1);
            i++;
            continue;
        }

        if (c == '`') {
            while (runCur < runs.size() && runs[runCur].start < i) runCur++;
            if (runCur < runs.size() && runs[runCur].start == i) {
                if (nextSame[runCur] != NPOS) {
                    size_t ck = nextSame[runCur];
                    std::string code =
                        t.substr(i + runs[runCur].len, runs[ck].start - (i + runs[runCur].len));
                    for (auto& ch : code)
                        if (ch == '\n' || ch == '\r') ch = ' ';
                    bool allSpace = code.find_first_not_of(' ') == NPOS;
                    if (code.size() >= 2 && code.front() == ' ' && code.back() == ' ' && !allSpace) {
                        code = code.substr(1, code.size() - 2);
                    }
                    pushAtom("<code>" + EscapeText(code) + "</code>");
                    i = runs[ck].start + runs[ck].len;
                    continue;
                }

                pushRange(i, runs[runCur].len);
                i += runs[runCur].len;
                continue;
            }
            pushRange(i, 1);
            i++;
            continue;
        }

        if (c == '!' && i + 1 < n && t[i + 1] == '[' && brMatch[i + 1] != 0xFFFFFFFFu) {
            size_t endPos = 0;
            std::string html;
            if (TryParseLinkAt(t, i + 2, brMatch[i + 1], true, cfg, depth, endPos, html)) {
                pushAtom(html);
                i = endPos;
                continue;
            }
        }

        if (c == '[' && brMatch[i] != 0xFFFFFFFFu) {
            size_t endPos = 0;
            std::string html;
            if (TryParseLinkAt(t, i + 1, brMatch[i], false, cfg, depth, endPos, html)) {
                pushAtom(html);
                i = endPos;
                continue;
            }
        }

        if (c == '<') {
            size_t e = i + 1;
            while (e < n && t[e] != '>' && t[e] != '\n' && t[e] != '<') e++;
            if (e < n && t[e] == '>') {
                std::string inner = t.substr(i + 1, e - i - 1);
                if (IsUriAutolink(inner)) {
                    pushAtom("<a href=\"" + NormalizeUri(inner) + "\">" + EscapeText(inner) +
                             "</a>");
                    i = e + 1;
                    continue;
                }
                if (IsEmailAutolink(inner)) {
                    pushAtom("<a href=\"mailto:" + NormalizeUri(inner) + "\">" + EscapeText(inner) +
                             "</a>");
                    i = e + 1;
                    continue;
                }
            }
            size_t htmlEnd = 0;
            if (cfg.allowHtml && IsInlineHtml(t, i, htmlEnd)) {
                pushAtom(t.substr(i, htmlEnd - i + 1));
                i = htmlEnd + 1;
                continue;
            }
            pushRange(i, 1);
            i++;
            continue;
        }

        if (c == '&') {
            std::string dec;
            size_t used = DecodeEntityAt(t, i, dec);
            if (used) {
                std::string esc = EscapeText(dec);
                pushAtom(esc);
                i += used;
                continue;
            }
            pushRange(i, 1);
            i++;
            continue;
        }

        if (c == '*' || c == '_' || (c == '~' && cfg.strike)) {
            size_t len = 0;
            while (i + len < n && t[i + len] == c) len++;
            bool beforeSpace = SpaceBeforeAt(t, i), afterSpace = SpaceAfterAt(t, i + len);
            bool beforePunct = PunctBeforeAt(t, i), afterPunct = PunctAfterAt(t, i + len);
            bool leftFlank = !afterSpace && (!afterPunct || beforeSpace || beforePunct);
            bool rightFlank = !beforeSpace && (!beforePunct || afterSpace || afterPunct);
            bool canOpen = false, canClose = false;
            if (c == '_') {
                canOpen = leftFlank && (!rightFlank || beforePunct);
                canClose = rightFlank && (!leftFlank || afterPunct);
            } else {
                canOpen = leftFlank;
                canClose = rightFlank;
            }
            if (c == '~' && len > 2) {
                canOpen = false;
                canClose = false;
            }

            if (!canOpen && !canClose) {
                pushRange(i, len);
                i += len;
                continue;
            }
            ITok tok;
            tok.k = ITok::Delim;
            tok.ch = c;
            tok.len = (int)len;
            tok.canOpen = canOpen;
            tok.canClose = canClose;
            items.push_back(std::move(tok));
            i += len;
            continue;
        }

        if (c == '\n') {
            size_t sp = 0, k = i;
            while (k > 0 && t[k - 1] == ' ') {
                sp++;
                k--;
            }
            if (!items.empty() && items.back().k == ITok::Text) {
                ITok& last = items.back();
                size_t have = 0;
                while (have < last.n && t[last.off + last.n - 1 - have] == ' ') have++;
                last.n -= (uint32_t)std::min(sp, have);
                if (last.n == 0) items.pop_back();
            }
            ITok tok;
            tok.k = (sp >= 2) ? ITok::HardBr : ITok::SoftBr;
            items.push_back(std::move(tok));
            i++;
            continue;
        }

        {

            if (specialEnd) {
                e = n;
            } else {
                if (specialPos == NPOS || specialPos < i) {
                    specialPos = t.find_first_of(specials, i);
                    if (specialPos == NPOS) specialEnd = true;
                }
                e = specialEnd ? n : specialPos;
            }
            if (cfg.autolink && e > i) {
                if (hardLimit == NPOS || hardLimit <= i) {
                    hardLimit = i;
                    while (hardLimit < n && !IsAutolinkHardStop(t[hardLimit])) ++hardLimit;
                }
                size_t ap = 0, ae = 0;
                std::string ah;
                if (FindAutolink(t, i, hardLimit, e, alCur, ap, ae, ah)) {
                    if (ap > i) pushRange(i, ap - i);
                    pushAtom(ah);
                    i = ae;
                    continue;
                }
            }
            if (e == i) {
                pushRange(i, 1);
                i++;
            } else {
                pushRange(i, e - i);
                i = e;
            }
        }
    }

    size_t bottoms[24] = {};
    auto bottomKey = [](char ch, bool canOpen, int len) {
        int ci = (ch == '*') ? 0 : (ch == '_' ? 1 : 2);
        return ci * 8 + (canOpen ? 4 : 0) + (len % 3);
    };
    for (auto it = items.begin(); it != items.end(); ++it) {
        if (it->k != ITok::Delim) continue;
        if (it->canClose && it->len > 0) {
            int key = bottomKey(it->ch, it->canOpen, it->len);
            size_t bottom = bottoms[key];
            while (it->len > 0) {
                int found = -1;
                for (int k = (int)delims.size() - 1; k >= (int)bottom; --k) {
                    DelimNode& d = delims[(size_t)k];
                    if (!d.active) continue;
                    if (d.it->ch != it->ch || !d.it->canOpen || d.it->len <= 0) continue;
                    if (it->ch != '~') {
                        int olen = d.it->len, clen = it->len;
                        if ((d.it->canClose || it->canOpen) && (olen + clen) % 3 == 0 &&
                            !(olen % 3 == 0 && clen % 3 == 0))
                            continue;
                    }
                    found = k;
                    break;
                }
                if (found < 0) {
                    if (!it->canOpen) bottoms[key] = delims.size();
                    break;
                }
                DelimNode& d = delims[(size_t)found];
                auto oit = d.it;
                int use;
                if (it->ch == '~')
                    use = std::min(oit->len, it->len);
                else
                    use = (oit->len >= 2 && it->len >= 2) ? 2 : 1;

                ITokList inner{ITokAlloc(&nodePool)};
                inner.splice(inner.end(), items, std::next(oit), it);
                spanStore.emplace_back(new ITokList(std::move(inner), ITokAlloc(&nodePool)));
                ITok span;
                span.k = ITok::Span;
                span.ch = it->ch;
                span.len = use;
                span.kids = spanStore.back().get();
                oit->len -= use;
                it->len -= use;
                items.insert(it, std::move(span));

                bool dropOpener = (oit->len == 0);
                delims.resize((size_t)found + (dropOpener ? 0 : 1));

                for (size_t& b : bottoms)
                    if (b > delims.size()) b = delims.size();
                if (it->len == 0) break;
            }
        }
        if (it->canOpen && it->len > 0) delims.push_back({it, true});
    }

    std::string out;
    out.reserve(t.size() + 16);
    struct Frame {
        const ITokList* list;
        ITokList::const_iterator cur;
        ITokList::const_iterator end;
        std::string closeTag;
    };
    std::vector<Frame> stack;
    stack.push_back({&items, items.begin(), items.end(), std::string()});
    while (!stack.empty()) {
        Frame& f = stack.back();
        if (f.cur == f.end) {
            out += f.closeTag;
            stack.pop_back();
            continue;
        }
        const ITok& tok = *f.cur;
        ++f.cur;
        switch (tok.k) {
        case ITok::Text:
            AppendEscaped(out, t, tok.off, tok.n);
            break;
        case ITok::Atom:
            out.append(atomPool, tok.off, tok.n);
            break;
        case ITok::SoftBr:
            out += cfg.softBreakAsBr ? "<br>\n" : "\n";
            break;
        case ITok::HardBr:
            out += "<br>\n";
            break;
        case ITok::Delim:
            out.append((size_t)tok.len, tok.ch);
            break;
        case ITok::Span: {
            std::string tag = (tok.ch == '~') ? "del" : (tok.len == 2 ? "strong" : "em");
            out += "<" + tag + ">";
            stack.push_back({tok.kids, tok.kids->begin(), tok.kids->end(), "</" + tag + ">"});
            break;
        }
        }
    }
    return out;
}

bool IsThematicBreak(const std::string& line) {
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return false;
    size_t p = ind.bytes, n = line.size();
    if (p >= n) return false;
    char c = line[p];
    if (c != '-' && c != '*' && c != '_') return false;
    size_t count = 0;
    for (size_t i = p; i < n; ++i) {
        char ch = line[i];
        if (ch == c) {
            count++;
        } else if (ch != ' ' && ch != '\t') {
            return false;
        }
    }
    return count >= 3;
}

bool IsSetextUnderline(const std::string& line, int& level) {
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return false;
    std::string s = RTrimStr(line.substr(ind.bytes));
    if (s.empty()) return false;
    char c = s[0];
    if (c != '=' && c != '-') return false;
    for (char ch : s)
        if (ch != c) return false;
    level = (c == '=') ? 1 : 2;
    return true;
}

int AtxLevel(const std::string& line) {
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return 0;
    size_t p = ind.bytes, n = line.size();
    size_t lv = 0;
    while (p + lv < n && line[p + lv] == '#') lv++;
    if (lv == 0 || lv > 6) return 0;
    size_t after = p + lv;
    if (after < n && line[after] != ' ' && line[after] != '\t') return 0;
    return (int)lv;
}

struct FenceInfo {
    bool ok = false;
    char ch = 0;
    size_t len = 0;
    size_t indent = 0;
    std::string info;
};

FenceInfo ParseFenceOpen(const std::string& line) {
    FenceInfo f;
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return f;
    size_t p = ind.bytes, n = line.size();
    if (p >= n) return f;
    char c = line[p];
    if (c != '`' && c != '~') return f;
    size_t len = 0;
    while (p + len < n && line[p + len] == c) len++;
    if (len < 3) return f;
    std::string info = TrimStr(line.substr(p + len));
    if (c == '`' && info.find('`') != std::string::npos) return f;
    f.ok = true;
    f.ch = c;
    f.len = len;
    f.indent = ind.cols;
    f.info = DecodeEntities(Unescape(info));
    return f;
}

bool IsFenceCloseLine(const std::string& line, char c, size_t len) {
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return false;
    size_t p = ind.bytes, n = line.size();
    size_t k = 0;
    while (p + k < n && line[p + k] == c) k++;
    if (k < len) return false;
    return TrimStr(line.substr(p + k)).empty();
}

bool TryStripQuotePrefix(const std::string& line, std::string& out) {
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return false;
    size_t p = ind.bytes;
    if (p >= line.size() || line[p] != '>') return false;

    if (p + 1 < line.size() && (line[p + 1] == ' ' || line[p + 1] == '\t')) {
        out = StripCols(line.substr(p + 1), 1, p + 1);
    } else {
        out.assign(line, p + 1, std::string::npos);
    }
    return true;
}

struct ListMarker {
    bool ok = false;
    bool ordered = false;
    char bullet = 0;
    char delim = 0;
    size_t contentCols = 0;
    size_t markerEndCols = 0;
    size_t markerEndBytes = 0;
    std::string number = "1";
};

ListMarker ParseListMarker(const std::string& line) {
    ListMarker m;
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return m;
    size_t p = ind.bytes, n = line.size();
    if (p >= n) return m;
    char c = line[p];
    size_t afterMarker = 0, markerEndCols = 0;
    if (c == '-' || c == '*' || c == '+') {
        m.bullet = c;
        m.ordered = false;
        afterMarker = p + 1;
        markerEndCols = ind.cols + 1;
    } else if (c >= '0' && c <= '9') {
        size_t j = p;
        while (j < n && line[j] >= '0' && line[j] <= '9') j++;
        if (j - p > 9) return m;
        if (j >= n || (line[j] != '.' && line[j] != ')')) return m;
        m.number = line.substr(p, j - p);
        m.delim = line[j];
        m.ordered = true;
        afterMarker = j + 1;
        markerEndCols = ind.cols + (j - p) + 1;
    } else {
        return m;
    }
    size_t col = markerEndCols, k = afterMarker;
    while (k < n && (line[k] == ' ' || line[k] == '\t')) {
        col += (line[k] == '\t') ? (4 - (col % 4)) : 1;
        k++;
    }
    size_t spaces = col - markerEndCols;
    if (k < n && spaces == 0) return m;
    if (k >= n) {
        m.contentCols = markerEndCols + 1;
    } else if (spaces <= 4) {
        m.contentCols = markerEndCols + spaces;
    } else {
        m.contentCols = markerEndCols + 1;
    }
    m.markerEndCols = markerEndCols;
    m.markerEndBytes = afterMarker;
    m.ok = true;
    return m;
}

bool ListMarkerHasContent(const std::string& line, const ListMarker& m) {
    if (!m.ok) return false;
    size_t p = m.markerEndBytes;
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) p++;
    return p < line.size();
}

bool HasUnescapedPipe(const std::string& s) {    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            i++;
            continue;
        }
        if (s[i] == '|') return true;
    }
    return false;
}

std::vector<std::string> SplitTableRow(const std::string& line) {
    std::vector<std::string> cells;
    std::string s = TrimStr(line);
    size_t begin = 0, end = s.size();
    if (!s.empty() && s[0] == '|') begin = 1;
    if (!s.empty() && s.back() == '|') {
        size_t bs = 0, k = s.size() - 1;
        while (k > 0 && s[k - 1] == '\\') {
            bs++;
            k--;
        }
        if (bs % 2 == 0) end = s.size() - 1;
    }
    std::string cur;
    for (size_t i = begin; i < end; ++i) {
        char c = s[i];
        if (c == '\\' && i + 1 < end && s[i + 1] == '|') {
            cur += '|';
            i++;
            continue;
        }
        if (c == '\\' && i + 1 < end) {
            cur += c;
            cur += s[i + 1];
            i++;
            continue;
        }
        if (c == '|') {
            cells.push_back(TrimStr(cur));
            cur.clear();
            continue;
        }
        cur += c;
    }
    cells.push_back(TrimStr(cur));
    return cells;
}

bool IsTableDelimiterCells(const std::vector<std::string>& cells) {
    if (cells.empty()) return false;
    for (const auto& c : cells) {
        if (c.empty()) return false;
        size_t b = 0, e = c.size();
        if (c[0] == ':') b++;
        if (e > b && c[e - 1] == ':') e--;
        if (e <= b) return false;
        for (size_t i = b; i < e; ++i)
            if (c[i] != '-') return false;
    }
    return true;
}

struct HtmlBlockInfo {
    bool ok = false;
    int kind = 0;
    std::string terminator;
};

const std::vector<std::string>& BlockTagNames() {
    static const std::vector<std::string> names = {
        "address", "article", "aside", "base", "basefont", "blockquote", "body",
        "caption", "center", "col", "colgroup", "dd", "details", "dialog", "dir",
        "div", "dl", "dt", "fieldset", "figcaption", "figure", "footer", "form",
        "frame", "frameset", "h1", "h2", "h3", "h4", "h5", "h6", "head", "header",
        "hr", "html", "iframe", "legend", "li", "link", "main", "menu", "menuitem",
        "nav", "noframes", "ol", "optgroup", "option", "p", "param", "section",
        "source", "summary", "table", "tbody", "td", "tfoot", "th", "thead",
        "title", "tr", "track", "ul", "script", "pre", "style", "textarea"};
    return names;
}

HtmlBlockInfo ParseHtmlBlockStart(const std::string& line) {
    HtmlBlockInfo info;
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return info;
    size_t p = ind.bytes, n = line.size();
    if (p >= n || line[p] != '<') return info;
    const std::string& rest = line;
    size_t base = p;
    auto starts = [&](const char* t, size_t len) { return line.compare(base, len, t) == 0; };
    (void)starts;

    if (line.compare(base, 4, "<!--") == 0) {
        info.ok = true;
        info.kind = 2;
        info.terminator = "-->";
        return info;
    }
    if (line.compare(base, 2, "<?") == 0) {
        info.ok = true;
        info.kind = 3;
        info.terminator = "?>";
        return info;
    }
    if (line.compare(base, 9, "<![CDATA[") == 0) {
        info.ok = true;
        info.kind = 5;
        info.terminator = "]]>";
        return info;
    }
    if (base + 2 < n && line[base + 1] == '!' && std::isalpha((unsigned char)line[base + 2])) {
        info.ok = true;
        info.kind = 4;
        info.terminator = ">";
        return info;
    }

    size_t q = base + 1;
    if (q < rest.size() && rest[q] == '/') q++;
    size_t ns = q;
    while (q < n && (std::isalnum((unsigned char)line[q]) || line[q] == '-')) q++;
    if (q == ns) return info;
    std::string name = line.substr(ns, q - ns);
    for (auto& c : name) c = (char)std::tolower((unsigned char)c);

    for (const auto& tag : BlockTagNames()) {
        if (name == tag) {
            info.ok = true;
            info.kind = 6;
            if (name == "script" || name == "pre" || name == "style" || name == "textarea") {
                info.kind = 1;
                info.terminator = "</" + name + ">";
            }
            return info;
        }
    }

    size_t endPos = 0;
    if (IsInlineHtml(line, base, endPos) && TrimStr(line.substr(endPos + 1)).empty()) {
        std::string inner = line.substr(base + 1, endPos - base - 1);
        if (IsUriAutolink(inner) || IsEmailAutolink(inner)) return info;
        info.ok = true;
        info.kind = 7;
    }
    return info;
}

bool InterruptsParagraph(const std::string& line) {
    if (IsBlank(line)) return true;
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return false;
    if (AtxLevel(line) > 0) return true;
    if (ParseFenceOpen(line).ok) return true;
    if (IsThematicBreak(line)) return true;
    std::string q;
    if (TryStripQuotePrefix(line, q)) return true;
    ListMarker m = ParseListMarker(line);

    if (m.ok && ListMarkerHasContent(line, m)) return !m.ordered || m.number == "1";
    if (ParseHtmlBlockStart(line).ok) return true;
    return false;
}

bool StartsNewBlock(const std::string& line) {
    if (IsBlank(line)) return true;
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return false;
    if (AtxLevel(line) > 0) return true;
    if (ParseFenceOpen(line).ok) return true;
    if (IsThematicBreak(line)) return true;
    std::string q;
    if (TryStripQuotePrefix(line, q)) return true;
    if (ParseListMarker(line).ok) return true;
    if (ParseHtmlBlockStart(line).ok) return true;
    return false;
}

std::string JoinLines(const std::vector<std::string>& lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) out += "\n";
        out += lines[i];
    }
    return out;
}

}

bool Markdown::TryParseFence(const std::vector<std::string>& lines, size_t& i, Block& out) {
    FenceInfo f = ParseFenceOpen(lines[i]);
    if (!f.ok) return false;
    std::string lang = f.info;
    if (!lang.empty()) {
        size_t sp = lang.find_first_of(" \t");
        if (sp != std::string::npos) lang = lang.substr(0, sp);
        if (!lang.empty() && lang[0] == '{') {
            size_t k = lang.find('}');
            std::string inner = (k == std::string::npos) ? lang.substr(1) : lang.substr(1, k - 1);
            if (!inner.empty() && inner[0] == '.') inner = inner.substr(1);
            lang = inner;
        }
    }
    std::string code;
    i++;
    while (i < lines.size()) {
        if (IsFenceCloseLine(lines[i], f.ch, f.len)) {
            i++;
            break;
        }

        std::string content = f.indent ? StripCols(lines[i], f.indent) : lines[i];
        code += content;
        code += "\n";
        i++;
    }
    out.type = BlockType::CodeBlock;
    out.language = lang;
    out.content = code;
    return true;
}

bool Markdown::TryParseIndentedCode(const std::vector<std::string>& lines, size_t& i,
                                    Block& out) {
    Indent ind = MeasureIndent(lines[i]);
    if (ind.cols < 4) return false;
    std::vector<std::string> codeLines;
    while (i < lines.size()) {
        const std::string& l = lines[i];
        if (IsBlank(l)) {

            codeLines.push_back(StripCols(l, 4));
            i++;
            continue;
        }
        Indent li = MeasureIndent(l);
        if (li.cols < 4) break;
        codeLines.push_back(StripCols(l, 4));
        i++;
    }
    while (!codeLines.empty() && codeLines.back().empty()) codeLines.pop_back();
    std::string code;
    for (const auto& l : codeLines) {
        code += l;
        code += "\n";
    }
    out.type = BlockType::CodeBlock;
    out.content = code;
    return true;
}

bool Markdown::TryParseBlockquote(const std::vector<std::string>& lines, size_t& i, int depth,
                                  Block& out, const std::vector<unsigned char>* inLazy) {
    std::string first;
    if (!TryStripQuotePrefix(lines[i], first)) return false;

    auto isParaLine = [](const std::string& s) {
        if (IsBlank(s)) return false;
        Indent si = MeasureIndent(s);
        if (si.cols >= 4) return false;
        char c = si.bytes < s.size() ? s[si.bytes] : '\0';
        if (c == '#' || c == '>' || c == '`' || c == '~') return false;
        if (c == '<') {
            HtmlBlockInfo hb = ParseHtmlBlockStart(s);
            if (hb.ok) return false;
        }
        if ((c == '-' || c == '*' || c == '_') && IsThematicBreak(s)) return false;
        if (c == '-' || c == '*' || c == '+' || (c >= '0' && c <= '9')) {
            ListMarker m = ParseListMarker(s);
            if (m.ok) return false;
        }
        return true;
    };
    auto isContainerLine = [](const std::string& s) {
        if (IsBlank(s)) return false;
        Indent si = MeasureIndent(s);
        if (si.cols > 3) return false;
        char c = si.bytes < s.size() ? s[si.bytes] : '\0';
        if (c == '>') return true;
        if (c == '-' || c == '*' || c == '+' || (c >= '0' && c <= '9')) {
            ListMarker m = ParseListMarker(s);
            if (m.ok && ListMarkerHasContent(s, m)) return true;
        }
        return false;
    };

    std::vector<std::string> inner;
    std::vector<unsigned char> lazyFlags;
    auto parentLazy = [&](size_t k) {
        return inLazy && k < inLazy->size() && (*inLazy)[k];
    };
    inner.push_back(first);
    lazyFlags.push_back(0);
    bool canLazy = isParaLine(first) || isContainerLine(first);
    i++;
    while (i < lines.size()) {
        const std::string& l = lines[i];
        if (IsBlank(l)) break;
        std::string rest;
        if (TryStripQuotePrefix(l, rest)) {
            inner.push_back(rest);
            lazyFlags.push_back(0);
            canLazy = isParaLine(rest) || isContainerLine(rest);
            i++;
            continue;
        }

        bool inheritedLazy = parentLazy(i);
        if (inheritedLazy || (canLazy && !InterruptsParagraph(l))) {
            inner.push_back(l);
            lazyFlags.push_back(1);
            i++;
            continue;
        }
        break;
    }
    out.type = BlockType::Blockquote;
    out.children = ParseBlocks(inner, depth + 1, &lazyFlags, nullptr);
    return true;
}

bool Markdown::TryParseTable(const std::vector<std::string>& lines, size_t& i, Block& out) {
    if (!m_enableTables) return false;
    if (i + 1 >= lines.size()) return false;
    if (!HasUnescapedPipe(lines[i])) return false;
    std::vector<std::string> head = SplitTableRow(lines[i]);
    std::vector<std::string> delim = SplitTableRow(lines[i + 1]);
    if (head.empty() || head.size() != delim.size()) return false;
    if (!IsTableDelimiterCells(delim)) return false;

    std::vector<int> align;
    for (const auto& c : delim) {
        bool l = !c.empty() && c.front() == ':';
        bool r = !c.empty() && c.back() == ':';
        if (l && r) align.push_back(2);
        else if (l) align.push_back(1);
        else if (r) align.push_back(3);
        else align.push_back(0);
    }
    out.type = BlockType::Table;
    out.rows.push_back(head);
    out.align = align;
    i += 2;
    while (i < lines.size()) {
        if (IsBlank(lines[i]) || !HasUnescapedPipe(lines[i])) break;
        std::vector<std::string> cells = SplitTableRow(lines[i]);
        cells.resize(head.size());
        out.rows.push_back(cells);
        i++;
    }
    return true;
}

bool Markdown::TryParseHtmlBlock(const std::vector<std::string>& lines, size_t& i, Block& out) {
    HtmlBlockInfo info = ParseHtmlBlockStart(lines[i]);
    if (!info.ok) return false;
    std::string content;
    if (info.terminator.empty()) {
        while (i < lines.size() && !IsBlank(lines[i])) {
            if (!content.empty()) content += "\n";
            content += lines[i];
            i++;
        }
    } else {
        while (i < lines.size()) {
            if (!content.empty()) content += "\n";
            content += lines[i];
            bool hit = lines[i].find(info.terminator) != std::string::npos;
            i++;
            if (hit) break;
        }
    }
    out.type = BlockType::HtmlBlock;
    out.content = content;
    return true;
}

bool Markdown::TryParseLinkDefinition(const std::vector<std::string>& lines, size_t& i) {
    const std::string& line = lines[i];
    Indent ind = MeasureIndent(line);
    if (ind.cols > 3) return false;
    size_t p = ind.bytes;
    if (p >= line.size() || line[p] != '[') return false;

    std::string buf;
    for (size_t extra = 0; extra < 8 && i + extra < lines.size(); ++extra) {
        const std::string& ln = lines[i + extra];
        if (extra > 0 && IsBlank(ln)) break;
        Indent ni = MeasureIndent(ln);
        if (extra > 0) buf += '\n';
        buf.append(ln, (extra == 0 ? p : ni.bytes), std::string::npos);
    }

    size_t q = 1;
    std::string label;
    bool closed = false;
    while (q < buf.size()) {
        char c = buf[q];
        if (c == '\\' && q + 1 < buf.size()) {

            label += c;
            label += buf[q + 1];
            q += 2;
            continue;
        }
        if (c == '[') return false;
        if (c == ']') {
            closed = true;
            break;
        }
        label += c;
        q++;
        if (label.size() > 999) return false;
    }
    if (!closed || label.empty()) return false;
    q++;
    if (q >= buf.size() || buf[q] != ':') return false;
    q++;

    size_t m = buf.size();
    auto skipWs = [&]() {
        while (q < m && (buf[q] == ' ' || buf[q] == '\t' || buf[q] == '\n')) q++;
    };

    skipWs();
    if (q >= m) return false;

    std::string dest;
    if (buf[q] == '<') {
        size_t e = q + 1;
        while (e < m && buf[e] != '>' && buf[e] != '\n' && buf[e] != '<') {
            if (buf[e] == '\\' && e + 1 < m) e++;
            e++;
        }
        if (e >= m || buf[e] != '>') return false;
        dest = DecodeEntities(Unescape(buf.substr(q + 1, e - q - 1)));
        q = e + 1;
    } else {
        size_t e = q;
        int paren = 0;
        while (e < m) {
            char c = buf[e];
            if (c == '\\' && e + 1 < m) {
                e += 2;
                continue;
            }
            if (c == '(') paren++;
            else if (c == ')') {
                if (paren == 0) return false;
                paren--;
            } else if ((c == ' ' || c == '\t' || c == '\n') && paren == 0) {
                break;
            }
            e++;
        }
        if (paren != 0 || e == q) return false;
        dest = DecodeEntities(Unescape(buf.substr(q, e - q)));
        q = e;
    }

    size_t afterDest = q;
    skipWs();
    std::string title;
    bool haveTitle = false;
    size_t usedEnd = afterDest;
    if (q > afterDest && q < m && (buf[q] == '"' || buf[q] == '\'' || buf[q] == '(')) {
        char open = buf[q];
        char close = (open == '(') ? ')' : open;
        size_t e = q + 1;
        while (e < m && buf[e] != close) {
            if (buf[e] == '\\' && e + 1 < m) e++;
            e++;
        }
        if (e < m) {
            size_t save = q;
            size_t lim = buf.find('\n', e + 1);
            if (lim == std::string::npos) lim = m;
            bool tailBlank = true;
            for (size_t t = e + 1; t < lim; ++t)
                if (buf[t] != ' ' && buf[t] != '\t') tailBlank = false;
            if (tailBlank) {
                title = DecodeEntities(Unescape(buf.substr(save + 1, e - save - 1)));
                haveTitle = true;
                usedEnd = lim;
            } else {
                q = save;
            }
        }
    }

    size_t usedLines;
    if (haveTitle) {
        usedLines = 1;
        for (size_t t = 0; t < usedEnd; ++t)
            if (buf[t] == '\n') usedLines++;
    } else {

        size_t e1 = buf.find('\n', afterDest);
        size_t lim = (e1 == std::string::npos) ? m : e1;
        for (size_t t = afterDest; t < lim; ++t)
            if (buf[t] != ' ' && buf[t] != '\t') return false;
        usedLines = 1;
        for (size_t t = 0; t < afterDest; ++t)
            if (buf[t] == '\n') usedLines++;
    }

    MarkdownRef ref;
    ref.dest = dest;
    ref.title = title;

    std::string key = NormalizeLabel(label);
    if (key.empty()) return false;
    if (m_refs.find(key) == m_refs.end()) m_refs[key] = ref;
    i += usedLines;
    return true;
}

bool Markdown::TryParseSetextHeading(const std::string& paraContent,
                                     const std::vector<std::string>& lines, size_t& i,
                                     Block& out) {
    int level = 0;
    if (paraContent.empty()) return false;
    if (i >= lines.size() || !IsSetextUnderline(lines[i], level)) return false;
    out.type = BlockType::Heading;
    out.level = level;
    out.content = paraContent;
    i++;
    return true;
}

auto Markdown::ParseBlocks(const std::vector<std::string>& lines, int depth,
                           const std::vector<unsigned char>* lazy,
                           bool* sawBlankBetweenBlocks) -> std::vector<Block> {
    std::vector<Block> blocks;
    size_t i = 0, n = lines.size();
    bool pendingBlank = false;

    auto emit = [&](Block&& b) {
        if (sawBlankBetweenBlocks && !blocks.empty() && pendingBlank) *sawBlankBetweenBlocks = true;
        pendingBlank = false;
        blocks.push_back(std::move(b));
    };

    if (depth > m_maxNesting) {
        std::string all = JoinLines(lines);
        if (!TrimStr(all).empty()) {
            Block b;
            b.type = BlockType::Paragraph;
            b.content = all;
            blocks.push_back(std::move(b));
        }
        return blocks;
    }

    while (i < n) {
        const std::string& line = lines[i];
        if (IsBlank(line)) {
            pendingBlank = true;
            i++;
            continue;
        }

        Block blk;
        Indent lind = MeasureIndent(line);
        char c0 = (lind.bytes < line.size()) ? line[lind.bytes] : '\0';
        if (lind.cols >= 4 && TryParseIndentedCode(lines, i, blk)) {
            emit(std::move(blk));
            continue;
        }
        if ((c0 == '`' || c0 == '~') && TryParseFence(lines, i, blk)) {
            emit(std::move(blk));
            continue;
        }
        int lv = (c0 == '#') ? AtxLevel(line) : 0;
        if (lv > 0) {
            std::string content = line.substr(lind.bytes + (size_t)lv);
            content = TrimStr(content);

            size_t e = content.size();
            while (e > 0 && content[e - 1] == '#') e--;
            if (e < content.size()) {
                if (e == 0) {
                    content.clear();
                } else if (content[e - 1] == ' ' || content[e - 1] == '\t') {
                    content = RTrimStr(content.substr(0, e));
                }
            }
            blk.type = BlockType::Heading;
            blk.level = lv;
            blk.content = content;
            emit(std::move(blk));
            i++;
            continue;
        }
        if ((c0 == '-' || c0 == '*' || c0 == '_') && IsThematicBreak(line)) {
            blk.type = BlockType::HorizontalRule;
            emit(std::move(blk));
            i++;
            continue;
        }
        if (c0 == '[' && TryParseLinkDefinition(lines, i)) continue;
        if (c0 == '<' && TryParseHtmlBlock(lines, i, blk)) {
            emit(std::move(blk));
            continue;
        }
        if (m_enableTables && HasUnescapedPipe(line) && TryParseTable(lines, i, blk)) {
            emit(std::move(blk));
            continue;
        }
        if (c0 == '>' && TryParseBlockquote(lines, i, depth, blk, lazy)) {
            emit(std::move(blk));
            continue;
        }
        if (lind.cols <= 3 && (c0 == '-' || c0 == '*' || c0 == '+' || (c0 >= '0' && c0 <= '9')) &&
            TryParseList(lines, i, depth, blk)) {
            emit(std::move(blk));
            continue;
        }

        std::string para;
        while (i < n) {
            const std::string& l = lines[i];
            if (IsBlank(l)) break;
            bool isLazy = lazy && (*lazy)[i];
            Indent li = MeasureIndent(l);
            if (!isLazy && li.cols <= 3) {
                char cc = (li.bytes < l.size()) ? l[li.bytes] : '\0';
                if (cc == '`' || cc == '~') {
                    if (ParseFenceOpen(l).ok) break;
                }
                if (cc == '#') {
                    if (AtxLevel(l) > 0) break;
                }
                if (cc == '-' || cc == '*' || cc == '_' || cc == '=') {
                    if (IsThematicBreak(l)) break;
                    int sl = 0;
                    if (!para.empty() && IsSetextUnderline(l, sl)) break;
                }
                if (cc == '>') break;
                if (cc == '<') {
                    HtmlBlockInfo hb = ParseHtmlBlockStart(l);
                    if (hb.ok && hb.kind <= 6) break;
                }
                if (cc == '-' || cc == '*' || cc == '+' || (cc >= '0' && cc <= '9')) {
                    ListMarker m = ParseListMarker(l);

                    if (m.ok && (!m.ordered || m.number == "1") && ListMarkerHasContent(l, m)) break;
                }
                if (m_enableTables && i + 1 < n && cc != '|' && HasUnescapedPipe(l)) {
                    std::vector<std::string> d = SplitTableRow(lines[i + 1]);
                    if (IsTableDelimiterCells(d) && d.size() == SplitTableRow(l).size()) break;
                }
            }
            if (!para.empty()) para += '\n';

            para.append(l, li.bytes, std::string::npos);
            i++;
        }
        para = RTrimStr(para);
        bool underlineLazy = lazy && i < n && (*lazy)[i];
        Block setext;
        if (!para.empty() && !underlineLazy && TryParseSetextHeading(para, lines, i, setext)) {
            emit(std::move(setext));
            continue;
        }
        if (!para.empty()) {
            blk.type = BlockType::Paragraph;
            blk.content = std::move(para);
            emit(std::move(blk));
        }
    }
    return blocks;
}

bool Markdown::TryParseList(const std::vector<std::string>& lines, size_t& i, int depth,
                            Block& out) {
    ListMarker first = ParseListMarker(lines[i]);
    if (!first.ok) return false;

    out.type = first.ordered ? BlockType::OrderedList : BlockType::UnorderedList;
    out.ordered = first.ordered;
    if (first.ordered) {

        std::string num = first.number;
        size_t nz = num.find_first_not_of('0');
        out.startNumber = (nz == std::string::npos) ? "0" : num.substr(nz);
    }

    bool loose = false;
    bool sameList = true;

    while (i < lines.size() && sameList) {
        if (IsThematicBreak(lines[i])) break;
        ListMarker m = ParseListMarker(lines[i]);
        if (!m.ok || m.ordered != first.ordered) break;
        if (!first.ordered && m.bullet != first.bullet) break;
        if (first.ordered && m.delim != first.delim) break;

        size_t contentCols = m.contentCols;
        std::vector<std::string> itemLines;
        std::vector<unsigned char> lazyFlags;

        itemLines.push_back(StripCols(lines[i].substr(m.markerEndBytes),
                                      contentCols - m.markerEndCols, m.markerEndCols));
        lazyFlags.push_back(0);
        i++;

        bool blankSeen = false;
        bool itemHasContent = !IsBlank(itemLines[0]);
        while (i < lines.size()) {
            const std::string& l = lines[i];
            if (IsBlank(l)) {
                size_t k = i;
                while (k < lines.size() && IsBlank(lines[k])) k++;
                if (k >= lines.size()) {
                    i = k;
                    break;
                }
                ListMarker nm = ParseListMarker(lines[k]);
                Indent ni = MeasureIndent(lines[k]);
                bool nextSameItem =
                    nm.ok && nm.ordered == first.ordered && ni.cols <= 3 &&
                    (first.ordered ? nm.delim == first.delim : nm.bullet == first.bullet);
                if (nextSameItem) {

                    loose = true;
                    for (; i < k; ++i) {
                        itemLines.push_back("");
                        lazyFlags.push_back(0);
                    }
                    break;
                }

                if (!itemHasContent) {
                    i = k;
                    blankSeen = true;
                    break;
                }
                Indent ci = MeasureIndent(lines[k]);
                if (ci.cols >= contentCols) {
                    for (; i < k; ++i) {
                        itemLines.push_back("");
                        lazyFlags.push_back(0);
                    }
                    blankSeen = true;
                    continue;
                }
                i = k;
                break;
            }
            Indent li = MeasureIndent(l);
            if (li.cols >= contentCols) {
                itemLines.push_back(StripCols(l, contentCols));
                lazyFlags.push_back(0);
                i++;
                continue;
            }
            ListMarker nm = ParseListMarker(l);
            if (nm.ok && li.cols <= 3) break;
            if (blankSeen) break;
            if (StartsNewBlock(l)) break;
            if (!itemHasContent) break;

            itemLines.push_back(l.substr(li.bytes));
            lazyFlags.push_back(1);
            i++;
        }

        while (!itemLines.empty() && IsBlank(itemLines.back())) {
            itemLines.pop_back();
            lazyFlags.pop_back();
        }

        Block item;
        item.type = BlockType::ListItem;
        bool itemSawBlank = false;
        item.children = ParseBlocks(itemLines, depth + 1, &lazyFlags, &itemSawBlank);

        if (itemSawBlank) loose = true;
        out.items.push_back(std::move(item));

        if (i >= lines.size()) break;
        ListMarker nm = ParseListMarker(lines[i]);
        sameList = nm.ok && nm.ordered == first.ordered && (!first.ordered ? nm.bullet == first.bullet
                                                                           : nm.delim == first.delim);
    }
    out.tight = !loose;
    return true;
}

void Markdown::RenderBlocksInto(const std::vector<Block>& blocks, bool tight,
                                std::string& html) {
    for (const auto& b : blocks) RenderBlockInto(b, tight, html);
}

void Markdown::RenderBlockInto(const Block& b, bool tight, std::string& html) {
    {
        switch (b.type) {
        case BlockType::Paragraph:
            if (tight) {
                html += RenderInline(b.content, 0);
            } else {
                html += "<p>";
                html += RenderInline(b.content, 0);
                html += "</p>\n";
            }
            break;

        case BlockType::Heading: {
            if (b.level >= 1 && b.level <= 6) {
                html += "<h";
                html += (char)('0' + b.level);
                html += ">";
                html += RenderInline(b.content, 0);
                html += "</h";
                html += (char)('0' + b.level);
                html += ">\n";
            }
            break;
        }

        case BlockType::CodeBlock:
            html += "<pre><code";
            if (!b.language.empty()) {
                html += " class=\"language-";
                html += EscapeHtml(b.language, true);
                html += "\"";
            }
            html += ">";
            html += EscapeText(b.content);
            html += "</code></pre>\n";
            break;

        case BlockType::HorizontalRule:
            html += "<hr>\n";
            break;

        case BlockType::HtmlBlock:
            if (m_allowRawHtml) {
                html += b.content;
                html += "\n";
            } else {
                html += "<p>";
                html += EscapeText(b.content);
                html += "</p>\n";
            }
            break;

        case BlockType::Blockquote:
            html += "<blockquote>\n";
            RenderBlocksInto(b.children, false, html);
            html += "</blockquote>\n";
            break;

        case BlockType::Table: {
            html += "<table>\n<thead>\n<tr>";
            const std::vector<std::string>& head = b.rows[0];
            for (size_t c = 0; c < head.size(); ++c) {
                html += "<th";
                int a = c < b.align.size() ? b.align[c] : 0;
                if (a == 1) html += " align=\"left\"";
                else if (a == 2) html += " align=\"center\"";
                else if (a == 3) html += " align=\"right\"";
                html += ">";
                html += RenderInline(head[c], 0);
                html += "</th>";
            }
            html += "</tr>\n</thead>\n";
            if (b.rows.size() > 1) {
                html += "<tbody>\n";
                for (size_t r = 1; r < b.rows.size(); ++r) {
                    html += "<tr>";
                    for (size_t c = 0; c < head.size(); ++c) {
                        html += "<td";
                        int a = c < b.align.size() ? b.align[c] : 0;
                        if (a == 1) html += " align=\"left\"";
                        else if (a == 2) html += " align=\"center\"";
                        else if (a == 3) html += " align=\"right\"";
                        html += ">";
                        if (c < b.rows[r].size()) html += RenderInline(b.rows[r][c], 0);
                        html += "</td>";
                    }
                    html += "</tr>\n";
                }
                html += "</tbody>\n";
            }
            html += "</table>\n";
            break;
        }

        case BlockType::UnorderedList:
        case BlockType::OrderedList: {
            if (b.type == BlockType::OrderedList) {
                html += "<ol";
                if (!b.startNumber.empty() && b.startNumber != "1") {
                    html += " start=\"";
                    html += EscapeHtml(b.startNumber, true);
                    html += "\"";
                }
                html += ">\n";
            } else {
                html += "<ul>\n";
            }
            for (const auto& item : b.items) {
                html += "<li>";
                bool firstBlock = true;
                for (const auto& child : item.children) {

                    if (firstBlock && m_enableTaskList && child.type == BlockType::Paragraph) {
                        const std::string& text = child.content;
                        size_t pos = text.find_first_not_of(" \t");
                        if (pos != std::string::npos && pos + 2 < text.size() &&
                            text[pos] == '[' && text[pos + 2] == ']' &&
                            (text[pos + 1] == ' ' || text[pos + 1] == 'x' ||
                             text[pos + 1] == 'X') &&
                            (pos + 3 == text.size() || text[pos + 3] == ' ' ||
                             text[pos + 3] == '\t')) {
                            bool checked = (text[pos + 1] == 'x' || text[pos + 1] == 'X');
                            size_t rest = pos + 3;
                            while (rest < text.size() &&
                                   (text[rest] == ' ' || text[rest] == '\t'))
                                rest++;
                            html += checked
                                        ? "<input type=\"checkbox\" checked disabled> "
                                        : "<input type=\"checkbox\" disabled> ";
                            html += RenderInline(text.substr(rest), 0);
                            firstBlock = false;
                            continue;
                        }
                    }
                    if (b.tight && child.type == BlockType::Paragraph) {
                        html += RenderInline(child.content, 0);
                        if (&child != &item.children.back()) html += "\n";
                    } else {
                        RenderBlockInto(child, b.tight, html);
                    }
                    firstBlock = false;
                }
                html += "</li>\n";
            }
            html += (b.type == BlockType::OrderedList) ? "</ol>\n" : "</ul>\n";
            break;
        }

        case BlockType::ListItem:
            RenderBlocksInto(b.children, tight, html);
            break;
        }
    }
}

std::string Markdown::RenderBlocks(const std::vector<Block>& blocks, bool tight) {
    std::string html;
    html.reserve(256);
    RenderBlocksInto(blocks, tight, html);
    return html;
}

Markdown::Markdown() = default;
Markdown::~Markdown() = default;

void Markdown::SetSoftBreakAsBr(bool enable) { m_softBreakAsBr = enable; }
void Markdown::SetAllowRawHtml(bool enable) { m_allowRawHtml = enable; }
void Markdown::SetEnableTables(bool enable) { m_enableTables = enable; }
void Markdown::SetEnableStrikethrough(bool enable) { m_enableStrikethrough = enable; }
void Markdown::SetEnableTaskList(bool enable) { m_enableTaskList = enable; }
void Markdown::SetEnableAutolink(bool enable) { m_enableAutolink = enable; }
void Markdown::SetMaxNesting(int depth) { m_maxNesting = depth < 1 ? 1 : depth; }

std::string Markdown::Trim(const std::string& s) { return TrimStr(s); }
std::string Markdown::RTrim(const std::string& s) { return RTrimStr(s); }
bool Markdown::IsBlankLine(const std::string& line) { return IsBlank(line); }

std::string Markdown::EscapeHtml(const std::string& text, bool inAttribute) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += inAttribute ? "&quot;" : "\""; break;
        case '\'': out += inAttribute ? "&#39;" : "'"; break;
        default: out += c; break;
        }
    }
    return out;
}

std::string Markdown::RenderInline(const std::string& text, int depth) const {
    InlineCfg cfg;
    cfg.refs = &m_refs;
    cfg.allowHtml = m_allowRawHtml;
    cfg.strike = m_enableStrikethrough;
    cfg.softBreakAsBr = m_softBreakAsBr;
    cfg.autolink = m_enableAutolink;
    cfg.maxDepth = m_maxNesting;
    return RenderInlineImpl(text, cfg, depth);
}

std::string Markdown::ToHtml(const std::string& markdown) {
    m_refs.clear();
    std::vector<std::string> blocksInput = SplitLines(markdown);
    std::vector<Block> blocks = ParseBlocks(blocksInput, 0);

    std::vector<std::string>().swap(blocksInput);
    std::string html;
    html.reserve(markdown.size() + markdown.size() / 4 + 64);
    RenderBlocksInto(blocks, false, html);
    return html;
}

}
