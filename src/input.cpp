#include "input.hpp"
#include <algorithm>
#include <cstdlib>

namespace input {
int listMax(int rows) { return std::max(0,rows-visible)*rowHeight; }
int listThumb(int rows) {
    return std::max(36,listHeight*visible/std::max(visible,rows));
}
int listSliderTop(int rows,int scroll) {
    int max=listMax(rows);
    if (!max) return firstRow;
    return firstRow+int(int64_t(std::clamp(scroll,0,max))*(listHeight-listThumb(rows))/max);
}
int listSliderOffset(int rows,int y) {
    int thumbSize=listThumb(rows),travel=listHeight-thumbSize;
    if (!travel) return 0;
    int pos=std::clamp(y-firstRow-thumbSize/2,0,travel);
    return int(int64_t(pos)*listMax(rows)/travel);
}
int topRow(const Screen &s) { return s.listScroll/rowHeight; }
int listRow(const Screen &s,int y) {
    if (y<firstRow || y>=listBottom) return -1;
    int index=(s.listScroll+y-firstRow)/rowHeight;
    return index<int(s.rows().size()) ? index : -1;
}

// Un glissement déplace le contenu au pixel près. La sélection reste sur
// une ligne entière et ne lance jamais une lecture pendant le mouvement.
void scrollTo(Screen &s,int offset) {
    int n=s.rows().size();
    s.listScroll=std::clamp(offset,0,listMax(n));
    int first=(s.listScroll+rowHeight-1)/rowHeight;
    int last=std::min(n,(s.listScroll+listHeight)/rowHeight)-1;
    s.cursor=std::clamp(s.cursor,first,std::max(first,last));
}
void selectList(Screen &s,int index) {
    int n=s.rows().size();
    s.cursor=std::clamp(index,0,std::max(0,n-1));
    int low=std::max(0,(s.cursor+1-visible)*rowHeight);
    s.listScroll=std::clamp(s.listScroll,low,std::min(s.cursor*rowHeight,listMax(n)));
}

Move stick(int x, int y) {
    x -= 128;
    y -= 128;
    if (std::max(std::abs(x),std::abs(y)) < 56) return Move::None;
    if (std::abs(x) > std::abs(y)) return x < 0 ? Move::Left : Move::Right;
    return y < 0 ? Move::Up : Move::Down;
}

Move seekStick(int x,int y) {
    // Réserver les deux tiers centraux au repos sans modifier le stick gauche.
    x-=128;
    if (std::abs(x)<86 || std::abs(y-128)>=std::abs(x)) return Move::None;
    return x<0 ? Move::Left : Move::Right;
}

int resultRow(int y) {
    return y<resultY || y>=resultY+int(searchGroups.size())*resultStep ? -1 : (y-resultY)/resultStep;
}

int resultHit(const Screen &s,int x,int y) {
    int row=resultRow(y);
    if (row<0 || x<resultLeft || x>=resultLeft+resultStride*(resultCards-1)+resultWidth) return -1;
    int dy=(y-resultY)%resultStep;
    int count=s.results[row].items.size();
    if (dy<resultTop) return count>resultCards && x>=resultMoreX ? resultCards : -1;
    int col=(x-resultLeft)/resultStride;
    if (dy>=resultTop+resultHeight || (x-resultLeft)%resultStride>=resultWidth || col>=count) return -1;
    return col;
}

void selectResult(Screen &s,int row,int column) {
    s.cursor=std::clamp(row,0,int(s.results.size())-1);
    int count=s.results[s.cursor].items.size();
    s.resultColumn=std::clamp(column,0,std::clamp(count-1,0,resultCards));
}

void moveResultRow(Screen &s,int step) {
    if (!step) return;
    for (int i=s.cursor+step;i>=0 && i<int(s.results.size());i+=step) {
        if (s.results[i].items.empty()) continue;
        selectResult(s,i,s.resultColumn);
        return;
    }
    if (step<0) s.searchFocus=true;
}

int homeRow(int y,int scroll) {
    return y<homeY || y>=455 ? -1 : (scroll+y-homeY)/rowStep;
}
int homeColumn(int x) {
    return x<homeX || x>=homeX+columns*cell ? -1 : (x-homeX)/cell;
}
int sliderTop(int scroll) {
    return scrollTop+scroll*(scrollBottom-scrollTop-thumb)/maxScroll;
}
int sliderOffset(int y) {
    constexpr int travel=scrollBottom-scrollTop-thumb;
    return std::clamp(y-scrollTop-thumb/2,0,travel)*maxScroll/travel;
}
int seekSecond(int x,int duration) {
    if (duration<=0) return -1;
    auto fraction=std::clamp(x-seekLeft,0,seekRight-seekLeft);
    return std::min(duration-1,(fraction*duration+(seekRight-seekLeft)/2)/(seekRight-seekLeft));
}
void selectHome(Screen &s,int row,int column) {
    s.cursor=std::clamp(row,0,int(s.overview.size())-1);
    auto &pos=s.columns[s.cursor];
    auto &first=s.first[s.cursor];
    int count=s.overview[s.cursor].size();
    pos=std::clamp(column,0,std::max(0,count-1));
    first=std::clamp(first,std::max(0,pos-columns+1),std::min(pos,std::max(0,count-columns)));
    s.homeScroll=std::clamp(s.homeScroll,std::max(0,(s.cursor-1)*rowStep),
                            std::min(maxScroll,s.cursor*rowStep));
}

Event Finger::update(int count,int px,int py,bool home,bool player,int scroll,int rows,bool paginated,bool results) {
    if (count>1) {
        bool seeking=drag==Kind::Seek;
        reset();
        return seeking ? Event{Kind::Cancel} : Event{};
    }
    if (blocked) {
        if (!count) blocked=false;
        return {};
    }
    if (!count) {
        if (!down) return {};
        down=false;
        auto event=drag;
        drag=Kind::None;
        if (event==Kind::Seek) return {Kind::Commit,lastX,y,0};
        if (!consumed) return {Kind::Tap,x,y,0};
        return {};
    }
    if (!down) {
        x=lastX=px; y=last=py;
        startScroll=scroll;
        down=true;
        consumed=false;
        if (player && x>=seekLeft-14 && x<=seekRight+14 && y>=471 && y<=534) drag=Kind::Seek;
        else if (home && x>=scrollX-18 && y>=homeY && y<458) {
            drag=Kind::Slider;
            // Garder le point saisi sous le doigt. Un appui sur la piste centre le curseur.
            int top=sliderTop(scroll);
            anchor=y>=top && y<top+thumb ? top+thumb/2-y : 0;
            consumed=true;
            return {drag,x,y+anchor,0};
        }
        else if (!home && !results && rows>visible && x>=scrollX-18 && y>=firstRow && y<458) {
            drag=Kind::ListSlider;
            consumed=true;
            int top=listSliderTop(rows,scroll),h=listThumb(rows);
            if (y<top || y>=top+h) startScroll=listSliderOffset(rows,y);
            return {drag,x,y,startScroll};
        }
        else drag=Kind::None;
        if (drag!=Kind::None) { consumed=true; return {drag,x,y,0}; }
        return {};
    }
    lastX=px;
    if (drag==Kind::Seek) return {drag,px,py,0};
    if (drag==Kind::Slider) return {drag,px,py+anchor,0};
    const int dx=px-x, dy=py-y;
    if (drag==Kind::ListSlider) {
        int travel=listHeight-listThumb(rows);
        int delta=travel ? int(int64_t(dy)*listMax(rows)/travel) : 0;
        int offset=py<=firstRow ? 0 : py>=listBottom ? listMax(rows) :
                   std::clamp(startScroll+delta,0,listMax(rows));
        return {drag,px,py,offset};
    }
    if (std::max(std::abs(dx),std::abs(dy))>12) consumed=true;
    if (results) {
        if (x>=resultLeft && resultRow(y)>=0 && dx< -68 && std::abs(dy)<36) {
            reset();
            return {Kind::Page,x,y,1};
        }
        return {};
    }
    if (x<200 || y<(home?homeY:firstRow) || y>=458) return {};
    if (!home && (drag==Kind::DragList || (consumed && std::abs(dy)>std::abs(dx)))) {
        if (paginated && ((startScroll==0 && dy>58) || (startScroll==listMax(rows) && dy< -58))) {
            reset();
            return {Kind::Page,x,y,dy<0 ? 1 : -1};
        }
        drag=Kind::DragList;
        return {drag,x,y,startScroll-dy};
    }
    if (home && (drag==Kind::DragHome || (consumed && std::abs(dy)>std::abs(dx)))) {
        int step=last-py;
        last=py;
        drag=Kind::DragHome;
        return {Kind::DragHome,x,y,step};
    }
    if (std::abs(dx)>68 && std::abs(dy)<36 && last==y) {
        reset();
        return {Kind::Page,x,y,dx<0 ? 1 : -1};
    }
    return {};
}
} // namespace input
