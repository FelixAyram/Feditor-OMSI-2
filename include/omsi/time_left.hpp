#pragma once
// How long a job of so many equal parts still takes, from the pace of the parts it has finished. They come in bunches (one
// a processor), so nothing is said until some have come, and what is said changes slowly.
#include <algorithm>

namespace omsi {

class TimeLeft {
public:
    // now: seconds of any steady clock. Seconds left, or -1 while it cannot be said.
    double tell(int done, int total, double now) {
        if (total <= 0 || done < last_ || total != total_) *this = TimeLeft{}, total_ = total;
        if (done > last_ && first_ < 0) first_ = done, since_ = now;
        if (done > last_) moved_ = now;
        last_ = done;
        if (total <= 0 || done >= total) return done >= total && total > 0 ? 0.0 : -1.0;
        const int came = done - first_;
        if (first_ < 0 || came < 3 || moved_ - since_ < 8.0) return -1.0;
        const double each = (moved_ - since_) / came;
        const double left = (std::max)(each * (total - done) - (now - moved_), each); // (the one on its way has begun)
        if (said_ < 0) said_ = left;
        else said_ = (std::max)(0.0, said_ - (now - told_)) * 0.98 + left * 0.02;
        if (left > said_ * 1.5 || left < said_ / 1.5) said_ = left; // (a stretch much slower or quicker than the ones before)
        told_ = now;
        return said_;
    }

private:
    int first_ = -1, last_ = 0, total_ = 0;
    double since_ = 0, moved_ = 0, said_ = -1, told_ = 0;
};

} // namespace omsi
