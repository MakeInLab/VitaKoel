#pragma once
#include "screen.hpp"

namespace input {
constexpr int rowStep=200, homeY=55, homeX=211, cell=178, columns=4;
constexpr int maxScroll=(int(categories.size())-2)*rowStep;
constexpr int scrollTop=68, scrollBottom=442, thumb=92, scrollX=942;
constexpr int seekLeft=635, seekRight=878;
constexpr int resultY=54, resultStep=134, resultLeft=218, resultStride=242;
constexpr int resultWidth=232, resultTop=38, resultHeight=84, resultMoreX=820;
int resultRow(int y);
int resultHit(const Screen &s,int x,int y);
void selectResult(Screen &s,int row,int column);
void moveResultRow(Screen &s,int step);
int homeRow(int y,int scroll);
int homeColumn(int x);
int sliderTop(int scroll);
int sliderOffset(int y);
int seekSecond(int x,int duration);
void selectHome(Screen &s,int row,int column);
constexpr int firstRow = 221, rowHeight = 46, visible = 5;
constexpr int menuY(int index) { return index == menuCount - 1 ? 381 : 102 + 37 * index; }
constexpr int shuffleLeft=410, shuffleWidth=168, shuffleTop=184, shuffleHeight=32;
constexpr int listHeight=visible*rowHeight, listBottom=firstRow+listHeight;
constexpr int languageTop=149, languageLeft=399, languageWidth=178;
int listMax(int rows);
int listThumb(int rows);
int listSliderTop(int rows, int scroll);
int listSliderOffset(int rows, int y);
void scrollTo(Screen &s,int offset);
void selectList(Screen &s,int index);
int listRow(const Screen &s,int y);
int topRow(const Screen &screen);

enum class Move { None, Up, Down, Left, Right };
Move stick(int x, int y);
Move seekStick(int x, int y);
enum class Kind { None, Tap, DragList, Page, DragHome, Slider, ListSlider, Seek, Commit, Cancel };
struct Event {
    Kind kind = Kind::None;
    int x = 0, y = 0, step = 0;
};
class Finger {
    int x = 0, y = 0, last = 0, lastX = 0, anchor = 0;
    Kind drag = Kind::None;
    int startScroll=0;
    bool down = false, consumed = false, blocked = false;
public:
    // Ignorer un doigt resté sur l’écran à la fermeture du clavier.
    void reset() { down = false; blocked = true; drag=Kind::None; }
    Event update(int count, int px, int py, bool home=false, bool player=false, int scroll=0,
                 int rows=0, bool paginated=false, bool results=false);
};
} // namespace input
