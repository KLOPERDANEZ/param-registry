#ifndef PARAMREG_GROUP_HPP
#define PARAMREG_GROUP_HPP

#include <functional>
#include <string>
#include <utility>

#include "parameter.hpp"
#include "subscription.hpp"
#include "update.hpp"

namespace paramreg {

class Registry;

// A cheap value type that prefixes parameter names with an accumulated dotted
// prefix. Refers to its owning Registry; copyable.
class Group {
public:
    template <class T>
    Parameter<T> declare(std::string name, T default_value, Validator<T> validator = {});

    template <class T>
    Parameter<T> declare(std::string name, T default_value, ParamOptions<T> opts);

    Group group(std::string prefix);

    Subscription subscribeGroup(std::string prefix, GroupCallback cb);

    const std::string& prefix() const noexcept { return prefix_; }

private:
    friend class Registry;
    Group(Registry* reg, std::string prefix) : registry_(reg), prefix_(std::move(prefix)) {}

    std::string qualify(const std::string& name) const {
        return prefix_.empty() ? name : prefix_ + "." + name;
    }

    Registry* registry_ = nullptr;
    std::string prefix_;
};

} // namespace paramreg

#endif // PARAMREG_GROUP_HPP
