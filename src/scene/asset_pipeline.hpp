#pragma once

#include <chrono>
#include <future>
#include <span>
#include <type_traits>
#include <utility>

namespace relay::scene_detail {

// One CPU-only decode at a time. Installation, progress and cancellation
// stay on the renderer owner thread. A future from std::async joins on
// unwind, so cancellation cannot leave a worker using the captured data.
template<class Item,class Decode,class Install,class Fits,class Pump>
void prepareInOrder(std::span<const Item> items,Decode decode,Install install,Fits fits,Pump pump) {
    using Result=std::invoke_result_t<Decode,Item>;
    std::future<Result> pending;
    const auto schedule=[&](Item item) {
        pending=std::async(std::launch::async|std::launch::deferred,decode,item);
    };
    for (std::size_t n=0;n<items.size();++n) {
        pump();
        if (!pending.valid()) schedule(items[n]);
        while (pending.wait_for(std::chrono::milliseconds(3))==std::future_status::timeout) pump();
        auto result=pending.get();
        if (n+1<items.size() && fits(result)) schedule(items[n+1]);
        install(items[n],std::move(result));
    }
}

} // namespace relay::scene_detail
