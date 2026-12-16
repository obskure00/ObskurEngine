#include "rpg/stats/formula.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace obskur::rpg {

// A recursive-descent parser emitting postfix code:
//   expr   := term (('+' | '-') term)*
//   term   := unary (('*' | '/') unary)*
//   unary  := '-' unary | power
//   power  := atom ('^' unary)?
//   atom   := number | name | name '(' args ')' | '(' expr ')'
class FormulaParser {
public:
    FormulaParser(std::string_view text, Formula& out) : text_(text), out_(out) {}

    bool parse(std::string* error) {
        if (!expr()) return fail(error);
        skip();
        if (pos_ < text_.size()) {
            why_ = std::format("unexpected '{}'", text_[pos_]);
            return fail(error);
        }
        return true;
    }

private:
    bool fail(std::string* error) const {
        if (error != nullptr) *error = std::format("column {}: {}", pos_ + 1, why_);
        return false;
    }
    void skip() {
        while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t')) ++pos_;
    }
    bool eat(char c) {
        skip();
        if (pos_ < text_.size() && text_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }
    void emit(Formula::Op op, double number = 0.0, std::size_t name = 0) {
        out_.code_.push_back({op, number, name});
    }
    bool expr() {
        if (!term()) return false;
        for (;;) {
            if (eat('+')) {
                if (!term()) return false;
                emit(Formula::Op::Add);
            } else if (eat('-')) {
                if (!term()) return false;
                emit(Formula::Op::Sub);
            } else {
                return true;
            }
        }
    }
    bool term() {
        if (!unary()) return false;
        for (;;) {
            if (eat('*')) {
                if (!unary()) return false;
                emit(Formula::Op::Mul);
            } else if (eat('/')) {
                if (!unary()) return false;
                emit(Formula::Op::Div);
            } else {
                return true;
            }
        }
    }
    bool unary() {
        if (eat('-')) {
            if (!unary()) return false;
            emit(Formula::Op::Neg);
            return true;
        }
        eat('+');
        return power();
    }
    bool power() {
        if (!atom()) return false;
        if (eat('^')) {
            if (!unary()) return false;
            emit(Formula::Op::Pow);
        }
        return true;
    }
    static bool nameStart(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    }
    static bool nameChar(char c) { return nameStart(c) || (c >= '0' && c <= '9') || c == '.'; }

    bool atom() {
        skip();
        if (pos_ >= text_.size()) {
            why_ = "a value is missing";
            return false;
        }
        const char c = text_[pos_];
        if ((c >= '0' && c <= '9') || c == '.') {
            const std::size_t start = pos_;
            while (pos_ < text_.size() &&
                   ((text_[pos_] >= '0' && text_[pos_] <= '9') || text_[pos_] == '.')) {
                ++pos_;
            }
            const std::string number(text_.substr(start, pos_ - start));
            if (std::count(number.begin(), number.end(), '.') > 1 || number == ".") {
                pos_ = start;
                why_ = std::format("{} is not a number", number);
                return false;
            }
            emit(Formula::Op::Number, std::stod(number));
            return true;
        }
        if (nameStart(c)) {
            const std::size_t start = pos_;
            while (pos_ < text_.size() && nameChar(text_[pos_])) ++pos_;
            const std::string name(text_.substr(start, pos_ - start));
            if (eat('(')) return call(name, start);
            auto& names = out_.names_;
            const auto it = std::find(names.begin(), names.end(), name);
            const std::size_t index = static_cast<std::size_t>(it - names.begin());
            if (it == names.end()) names.push_back(name);
            emit(Formula::Op::Name, 0.0, index);
            return true;
        }
        if (eat('(')) {
            if (!expr()) return false;
            if (!eat(')')) {
                why_ = "')' is missing";
                return false;
            }
            return true;
        }
        why_ = std::format("unexpected '{}'", c);
        return false;
    }
    bool call(const std::string& name, std::size_t start) {
        struct Fn {
            const char* name;
            Formula::Op op;
            int args;
        };
        static constexpr Fn kFns[] = {
            {"min", Formula::Op::Min, 2},     {"max", Formula::Op::Max, 2},
            {"floor", Formula::Op::Floor, 1}, {"ceil", Formula::Op::Ceil, 1},
            {"round", Formula::Op::Round, 1}, {"abs", Formula::Op::Abs, 1},
            {"clamp", Formula::Op::Clamp, 3}};
        const Fn* fn = nullptr;
        for (const Fn& f : kFns) {
            if (name == f.name) fn = &f;
        }
        if (fn == nullptr) {
            pos_ = start;
            why_ = std::format("no function {}", name);
            return false;
        }
        int args = 0;
        if (!eat(')')) {
            do {
                if (!expr()) return false;
                ++args;
            } while (eat(','));
            if (!eat(')')) {
                why_ = "')' is missing";
                return false;
            }
        }
        if (args != fn->args) {
            pos_ = start;
            why_ = std::format("{} takes {} argument{}", name, fn->args, fn->args == 1 ? "" : "s");
            return false;
        }
        emit(fn->op);
        return true;
    }

    std::string_view text_;
    Formula& out_;
    std::size_t pos_ = 0;
    std::string why_;
};

std::optional<Formula> Formula::compile(std::string_view text, std::string* error) {
    Formula f;
    f.text_ = std::string(text);
    FormulaParser parser(text, f);
    if (!parser.parse(error)) return std::nullopt;
    return f;
}

Formula Formula::constant(double value) {
    Formula f;
    f.text_ = std::format("{}", value);
    f.code_.push_back({Op::Number, value, 0});
    return f;
}

namespace {

// Whole exponents (the usual case: level ^ 2) multiply, so they give the same bits everywhere;
// others go to std::pow, whose last bit may differ between C libraries.
double power(double a, double b) {
    if (b == std::floor(b) && std::abs(b) <= 64.0) {
        double r = 1.0;
        for (int i = 0; i < static_cast<int>(std::abs(b)); ++i) r *= a;
        return b < 0.0 ? (r == 0.0 ? 0.0 : 1.0 / r) : r;
    }
    return std::pow(a, b);
}

} // namespace

double Formula::evaluate(const std::vector<double>& values) const {
    return evaluate([&values](std::size_t i) { return i < values.size() ? values[i] : 0.0; });
}

double Formula::evaluate(const std::function<double(std::size_t)>& lookup) const {
    double stack[64];
    std::size_t top = 0;
    std::vector<double> big; // formulas deeper than the fixed stack (never in practice)
    if (code_.size() > std::size(stack)) big.resize(code_.size());
    double* s = big.empty() ? stack : big.data();
    for (const Instr& in : code_) {
        switch (in.op) {
        case Op::Number:
            s[top++] = in.number;
            break;
        case Op::Name:
            s[top++] = lookup(in.name);
            break;
        case Op::Neg:
            s[top - 1] = -s[top - 1];
            break;
        case Op::Floor:
            s[top - 1] = std::floor(s[top - 1]);
            break;
        case Op::Ceil:
            s[top - 1] = std::ceil(s[top - 1]);
            break;
        case Op::Round:
            s[top - 1] = std::round(s[top - 1]);
            break;
        case Op::Abs:
            s[top - 1] = std::abs(s[top - 1]);
            break;
        case Op::Clamp: {
            const double hi = s[--top];
            const double lo = s[--top];
            s[top - 1] = std::max(lo, std::min(hi, s[top - 1]));
            break;
        }
        default: {
            const double b = s[--top];
            double& a = s[top - 1];
            switch (in.op) {
            case Op::Add:
                a = a + b;
                break;
            case Op::Sub:
                a = a - b;
                break;
            case Op::Mul:
                a = a * b;
                break;
            case Op::Div:
                a = b == 0.0 ? 0.0 : a / b;
                break; // a zero divisor gives 0, never inf
            case Op::Pow:
                a = power(a, b);
                break;
            case Op::Min:
                a = std::min(a, b);
                break;
            case Op::Max:
                a = std::max(a, b);
                break;
            default:
                break;
            }
        }
        }
    }
    const double r = top > 0 ? s[top - 1] : 0.0;
    return std::isfinite(r) ? r : 0.0;
}

} // namespace obskur::rpg
