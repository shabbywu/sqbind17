#pragma once
#include "sqbind17/detail/types/sqvm.hpp"
#include <squirrel.h>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace sqbind17 {
namespace detail {
class stack_guard {
  public:
    stack_guard(VM v) : vm(v) {
        top = sq_gettop(*vm);
    }
    ~stack_guard() {
        sq_settop(*vm, top);
    }

  private:
    VM vm;
    SQInteger top;

  public:
    int offset() {
        return sq_gettop(*vm) - top;
    }
};

template <class Arg> inline void generic_stack_push(VM vm, Arg &&arg) {
    sq_pushobject(*vm, generic_cast<Arg, SQObjectPtr>(vm, std::forward<Arg>(arg)));
}

template <class Return> inline Return generic_stack_get(VM vm, SQInteger index) {
    // sq305's sq_getstackobj indexes the stack without checking the range.
    const auto top = sq_gettop(*vm);
    if (!index || index > top || index < -top)
        throw value_error("missing argument");
    if constexpr (std::is_same_v<Return, bool>) {
        if (vm.holder->sqrat) {
            SQBool value = SQFalse;
            sq_tobool(*vm, index, &value);
            return value != SQFalse;
        }
    }
    HSQOBJECT ref;
    sq_getstackobj(*vm, index, &ref);
    if constexpr (std::is_integral_v<Return> && !std::is_same_v<Return, bool>) {
        if (sizeof(Return) <= 4 && vm.holder->sqrat && sq_type(ref) == OT_FLOAT) {
            // Match the 32-bit x86 conversion before narrowing, even when out of range.
            const double f = static_cast<double>(_float(ref));
            const auto whole = f >= -2147483648.0 && f < 2147483648.0
                                   ? static_cast<std::int32_t>(f)
                                   : std::numeric_limits<std::int32_t>::min();
            return static_cast<Return>(whole);
        }
    }
    return generic_cast<HSQOBJECT, Return>(vm, std::forward<HSQOBJECT>(ref));
}

} // namespace detail
} // namespace sqbind17
