#pragma once
// Opt-in registration experiment for a sq305 host. Never changes the defaults of Table::bindFunc.
#include <sqbind17/sqbind17.hpp>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace sqbind17 {

// A registration view only. The host retains the VM, table/class and bound native instances.
class SqratBinding {
    detail::VM vm;
    SQObjectPtr receiver;

    static std::string key(const char *name, SQInteger count) {
        return std::string("__sqrat_ol_ ") + name + "_" + std::to_string(count);
    }

    // sq305 passes the receiver and one free variable (the public name).
    template <bool returnsValue> static SQInteger dispatch(HSQUIRRELVM v) {
        const SQInteger count = sq_gettop(v) - 2;
        const SQChar *name = nullptr;
        if (count < 0 || SQ_FAILED(sq_getstring(v, -1, &name)))
            return sq_throwerror(v, "invalid overload receiver");
        try {
            auto slot = key(name, count);
            sq_pushstring(v, slot.c_str(), -1);
            if (SQ_FAILED(sq_get(v, 1)))
                return sq_throwerror(v, "no matching overload");
            for (SQInteger i = 1; i <= count + 1; ++i)
                sq_push(v, i);
            if (SQ_FAILED(sq_call(v, count + 1, returnsValue, SQFalse))) {
                sq_getlasterror(v);
                return sq_throwobject(v);
            }
            return returnsValue ? 1 : 0;
        }
        catch (const std::exception &e) {
            return sq_throwerror(v, e.what());
        }
    }

    template <class R, class F> SqratBinding &publish(const char *name, F fn, bool overloaded) {
        if (!name)
            throw value_error("missing method name");
        if constexpr (std::is_pointer_v<F> || std::is_member_pointer_v<F>) {
            if (!fn)
                throw value_error("missing function");
        }
        detail::stack_guard top(vm);
        auto caller = detail::to_cpp_function(std::move(fn));
        const auto count = caller->get_nargs();
        using Signature = detail::function_signature_t<F>;
        auto closure = detail::NativeClosure<Signature>::Create(caller, vm);
        sq_pushobject(*vm, receiver);
        if (overloaded) {
            sq_pushstring(*vm, name, -1);
            sq_pushstring(*vm, name, -1);
            sq_newclosure(*vm, &dispatch<!std::is_void_v<R>>, 1);
            if (SQ_FAILED(sq_newslot(*vm, -3, SQFalse)))
                throw value_error("overload registration failed");
        }
        const auto slot = overloaded ? key(name, count) : std::string(name);
        sq_pushstring(*vm, slot.c_str(), -1);
        sq_pushobject(*vm, closure.holder->GetSQObjectPtr());
        if (!overloaded && SQ_FAILED(sq_setparamscheck(*vm, count + 1, nullptr)))
            throw value_error("parameter check failed");
        if (SQ_FAILED(sq_newslot(*vm, -3, SQFalse)))
            throw value_error("method registration failed");
        return *this;
    }

    template <class F> struct Result;
    template <class R, class... A> struct Result<R(A...)> {
        using type = R;
    };
    template <class R, class... A> struct Result<R(A...) const> {
        using type = R;
    };

    template <class T, class C, class R, class... A> static auto bind(T *object, R (C::*method)(A...)) {
        if (!object || !method)
            throw value_error("missing bound instance or method");
        return [object, method](A... args) -> R { return (object->*method)(std::forward<A>(args)...); };
    }
    template <class T, class C, class R, class... A> static auto bind(T *object, R (C::*method)(A...) const) {
        if (!object || !method)
            throw value_error("missing bound instance or method");
        return [object, method](A... args) -> R { return (object->*method)(std::forward<A>(args)...); };
    }

  public:
    // The receiver, borrowed native targets and raw VM must outlive their use.
    explicit SqratBinding(detail::Table &t) : vm(t.holder->GetSQVM(), false), receiver(t.holder->GetSQObjectPtr()) {
        vm.holder->sqrat = true;
    }
    template <class C, class B>
    explicit SqratBinding(detail::ClassDef<C, B> &t)
        : vm(t.holder->holder->GetSQVM(), false), receiver(t.holder->holder->GetSQObjectPtr()) {
        vm.holder->sqrat = true;
    }

    template <class F> SqratBinding &Func(const char *name, F fn) {
        return publish<typename Result<detail::function_signature_t<F>>::type>(name, std::move(fn), false);
    }
    template <class F> SqratBinding &Overload(const char *name, F fn) {
        return publish<typename Result<detail::function_signature_t<F>>::type>(name, std::move(fn), true);
    }
    template <class T, class F> SqratBinding &MemberFunc(const char *name, T *object, F fn) {
        return Func(name, bind(object, fn));
    }
    template <class T, class F> SqratBinding &MemberOverload(const char *name, T *object, F fn) {
        return Overload(name, bind(object, fn));
    }
};

// Opt in per property. The original class VM and its other methods keep their own conversion rules.
template <class C, class Base = void> class SqratProperties {
    detail::ClassDef<C, Base> &type;
    detail::VM vm;

  public:
    explicit SqratProperties(detail::ClassDef<C, Base> &cls) : type(cls), vm(cls.holder->holder->GetSQVM(), false) {
        vm.holder->sqrat = true;
    }

    template <class Getter, class Setter> SqratProperties &defProperty(std::string name, Getter getter, Setter setter) {
        if constexpr (std::is_pointer_v<Getter> || std::is_member_pointer_v<Getter>) {
            if (!getter)
                throw value_error("missing property getter");
        }
        if constexpr (std::is_pointer_v<Setter> || std::is_member_pointer_v<Setter>) {
            if (!setter)
                throw value_error("missing property setter");
        }
        type.holder->defProperty(std::move(name), std::move(getter), std::move(setter), vm);
        return *this;
    }

    template <class Getter> SqratProperties &defReadonlyProperty(std::string name, Getter getter) {
        auto reject = [name](SQObjectPtr, SQObjectPtr) { throw value_error(name + " is read-only"); };
        return defProperty(std::move(name), std::move(getter), std::move(reject));
    }

    template <class P> SqratProperties &var(std::string name, P C::*field) {
        if (!field)
            throw value_error("missing member field");
        return defProperty(
            std::move(name), [field](C *self) { return self->*field; },
            [field](C *self, P value) { self->*field = std::move(value); });
    }
};
} // namespace sqbind17
