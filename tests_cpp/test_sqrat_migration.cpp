#include <sqbind17/sqbind17.hpp>
#if SQUIRREL_VERSION_NUMBER == 305
#include <sqbind17/sqrat.hpp>
#endif
#include <iostream>
#include <stdexcept>
#include <string>

using namespace sqbind17;

struct Counter {
    Counter() = default;
    explicit Counter(int value) : value(value) {
    }

    int get() const {
        return value;
    }

    void set(int next) {
        value = next;
    }

    int value = 0;
    bool flag = false;
    unsigned char small = 0;
    static int shared;
};

int Counter::shared = 3;

struct Animal {
    virtual ~Animal() = default;
    virtual std::string speak() {
        return "silent";
    }
};

struct Cat : Animal {
    std::string speak() override {
        return "meow";
    }
};

static std::string makeSpeak(Animal &animal) {
    return animal.speak();
}

static void setTableValue(detail::Table &table, const char *key, int value) {
    table.set(key, value);
}

static void setArrayValue(detail::Array &array, int index, int value) {
    array.set(index, value);
}

static std::string echoString(std::string value) {
    return value;
}

int main() {
    try {
        detail::GenericVM vm;

        detail::ClassDef<Counter> counter(vm.GetVM(), "Counter");
        counter.ctor<>()
            .ctor<int>()
            .var("value", &Counter::value)
            .defReadonlyProperty("readonlyValue", &Counter::get)
            .staticVar("shared", &Counter::shared)
            .func("set", &Counter::set);
#if SQUIRREL_VERSION_NUMBER == 305
        SqratProperties(counter)
            .var("enabled", &Counter::flag)
            .var("small", &Counter::small)
            .defProperty("number", &Counter::get, &Counter::set)
            .defProperty(
                "custom", [](Counter *self) { return self->value; },
                [](Counter *self, int value) { self->set(value + 1); })
            .defProperty(
                "status", [](Counter *self) { return self->flag ? 1 : 0; },
                [](Counter *self, bool enabled) { self->flag = enabled; })
            .defReadonlyProperty("snapshot", [](Counter *self) { return self->get(); });
        try {
            SqratProperties(counter).defProperty("number", &Counter::get, static_cast<void (Counter::*)(int)>(nullptr));
            throw std::runtime_error("missing setter accepted");
        }
        catch (const value_error &) {
        }
        counter.var("plainBool", &Counter::flag);
        SqratBinding(counter).Func("checkedSet", &Counter::set);
#endif
        vm.getroottable()->bind("Counter", counter);

        detail::ClassDef<Animal> animal(vm.GetVM(), "Animal");
        animal.ctor<>().func("speak", &Animal::speak);
        vm.getroottable()->bind("Animal", animal);

        detail::ClassDef<Cat, Animal> cat(vm.GetVM(), "Cat");
        cat.ctor<>().func("speak", &Cat::speak);
        vm.getroottable()->bind("Cat", cat);

        vm.bindFunc("makeSpeak", &makeSpeak);
        vm.bindFunc("setTableValue", &setTableValue);
        vm.bindFunc("setArrayValue", &setArrayValue);
        vm.bindFunc("echoString", &echoString);

        detail::ConstTable(vm.GetVM()).Const("Version", "1.0.0");

        vm.ExecuteString(R"(
        local c = Counter(7);
        if (c.value != 7) throw "bad constructor";
        c.set(9);
        if (c.readonlyValue != 9) throw "bad readonly property";
        c.shared = 42;
        local c2 = Counter();
        if (c2.shared != 42) throw "bad static var";
        if (typeof c2 != "Counter") throw "bad typeof";

        local cat = Cat();
        if (makeSpeak(cat) != "meow") throw "bad inherited cast";
        if (echoString("ok") != "ok") throw "bad string argument";

        local table = {};
        setTableValue(table, "answer", 42);
        if (table.answer != 42) throw "bad table reference";

        local array = [0, 0];
        setArrayValue(array, 1, 12);
        if (array[1] != 12) throw "bad array reference";

        if (Version != "1.0.0") throw "bad const table";
    )");

#if SQUIRREL_VERSION_NUMBER == 305
        const auto top = sq_gettop(vm.GetSQVM());
        auto result = vm.ExecuteString<int>(R"(
            local a = Counter(1), b = Counter(2);
            a.enabled = [];
            if (!a.enabled || b.enabled) throw "wrong receiver or truth conversion";
            a.enabled = null;
            if (a.enabled) throw "null must be false";
            a.status = {};
            if (a.status != 1) throw "use setter type for conversion";
            a.small = -1.75;
            if (a.small != 255) throw "truncate before narrowing";
            a.number = 3.0e30;
            if (a.number != 0x80000000) throw "out of range conversion";
            a.custom = -7.9;
            if (a.snapshot != -6 || b.number != 2) throw "explicit receiver";
            local rejected = 0;
            try { a.plainBool = []; } catch (e) { ++rejected; }
            try { a.snapshot = 0; } catch (e) { ++rejected; }
            try { a.custom = {}; } catch (e) { ++rejected; }
            try { a.checkedSet(); } catch (e) { ++rejected; }
            try { a.checkedSet(1, 2); } catch (e) { ++rejected; }
            if (rejected != 5 || a.number != -6) throw "validation or error recovery";
            a.checkedSet(42.9);
            return a.custom;
        )");
        if (result != 42 || sq_gettop(vm.GetSQVM()) != top)
            throw std::runtime_error("property call changed stack or receiver");
#endif
        detail::ClassRegistry::release(vm.GetSQVM());
        return 0;
    }
    catch (const std::exception &e) {
        std::cerr << "test_sqrat_migration failed: " << e.what() << std::endl;
        return 1;
    }
}
