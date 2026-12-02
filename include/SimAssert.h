#pragma once

#include <ostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>

namespace gfsim {

class AssertionError : public std::runtime_error {
public:
    AssertionError(const char* expression, const char* file, int line,
                   const char* function, const std::string& detail);
};

class AssertStream {
public:
    AssertStream(bool passed, const char* expression, const char* file,
                 int line, const char* function)
        : passed_(passed)
    {
        // Successful checks need neither a stream nor diagnostic metadata.
        if (!passed_) {
            expression_ = expression;
            file_ = file;
            line_ = line;
            function_ = function;
            detail_.reset(new std::ostringstream);
        }
    }

    AssertStream(const AssertStream&) = delete;
    AssertStream& operator=(const AssertStream&) = delete;
    ~AssertStream() noexcept(false)
    {
        if (!passed_) Fail();
    }

    template <typename T>
    AssertStream& operator<<(const T& value)
    {
        if (!passed_) {
            *detail_ << value;
        }
        return *this;
    }

    AssertStream& operator<<(std::ostream& (*manipulator)(std::ostream&))
    {
        if (!passed_) {
            manipulator(*detail_);
        }
        return *this;
    }

private:
    [[noreturn]] void Fail();
    bool passed_;
    const char* expression_;
    const char* file_;
    int line_;
    const char* function_;
    std::unique_ptr<std::ostringstream> detail_;
};

} // namespace gfsim

#define GFSIM_ASSERT(condition) \
    ::gfsim::AssertStream(static_cast<bool>(condition), #condition, \
                          __FILE__, __LINE__, __func__)
