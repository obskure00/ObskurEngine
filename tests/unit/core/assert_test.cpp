#include "core/assert.hpp"

#include <doctest/doctest.h>

#include <string>

namespace {

int gFailures = 0;
std::string gCondition;
std::string gMessage;
int gLine = 0;

void recordFailure(const obskur::AssertInfo& info) {
    ++gFailures;
    gCondition = info.condition;
    gMessage = info.message;
    gLine = info.line;
}

struct HandlerScope {
    obskur::AssertHandler previous;
    HandlerScope() : previous(obskur::setAssertHandler(&recordFailure)) {
        gFailures = 0;
        gCondition.clear();
        gMessage.clear();
    }
    ~HandlerScope() { obskur::setAssertHandler(previous); }
};

} // namespace

TEST_CASE("OBSKUR_VERIFY calls the handler only on failure") {
    HandlerScope scope;
    int evaluated = 0;
    OBSKUR_VERIFY(++evaluated == 1);
    CHECK(gFailures == 0);
    CHECK(evaluated == 1);

    const int value = 3;
    const int line = __LINE__ + 1;
    OBSKUR_VERIFY(value == 4);
    CHECK(gFailures == 1);
    CHECK(gCondition == "value == 4");
    CHECK(gMessage.empty());
    CHECK(gLine == line);

    OBSKUR_VERIFY(value > 10, "value {} is too small", value);
    CHECK(gFailures == 2);
    CHECK(gMessage == "value 3 is too small");
}

TEST_CASE("OBSKUR_ASSERT follows OBSKUR_ASSERTS") {
    HandlerScope scope;
    int evaluated = 0;
    OBSKUR_ASSERT(++evaluated < 0, "count {}", evaluated);
#if OBSKUR_ASSERTS
    CHECK(gFailures == 1);
    CHECK(evaluated == 1);
    CHECK(gMessage == "count 1");
#else
    CHECK(gFailures == 0);
    CHECK(evaluated == 0); // not evaluated in release builds
#endif
}

TEST_CASE("setAssertHandler returns the previous handler and nullptr restores the default") {
    const obskur::AssertHandler original = obskur::setAssertHandler(&recordFailure);
    CHECK(obskur::setAssertHandler(nullptr) == &recordFailure);
    CHECK(obskur::setAssertHandler(original) == original); // nullptr installed the default
}
