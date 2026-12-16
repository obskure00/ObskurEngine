#pragma once

// The stat formula language (ARCHITECTURE.md §15.3, roadmap M12.1): small, deterministic
// arithmetic compiled once when records load, so no Lua runs when a stat is evaluated.
//
//   20 + 5 * vit + 2 * level
//   max(1, floor(str * 1.5 - armour / 4))
//   100 * level ^ 1.5
//
// Numbers, names (attributes, other stats, `level`), + - * / ^ (power, right-associative),
// unary minus, parentheses, and the functions min, max, floor, ceil, round, abs, clamp(x, lo,
// hi). Evaluation is plain IEEE double arithmetic in a fixed order, so it gives the same
// result on every platform built with the engine's deterministic math flags; whole powers
// multiply, and only fractional powers go through std::pow. Division by zero gives 0.

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::rpg {

class Formula {
public:
    // Compiles text; nullopt with "column N: why" in *error for a malformed formula.
    static std::optional<Formula> compile(std::string_view text, std::string* error = nullptr);
    // A formula that is just a number.
    static Formula constant(double value);

    // The names it reads, each once, in first-use order.
    const std::vector<std::string>& names() const { return names_; }
    const std::string& text() const { return text_; }
    // Evaluates with each name's value from lookup (indexed like names()).
    double evaluate(const std::function<double(std::size_t name)>& lookup) const;
    // Evaluates with values given in names() order.
    double evaluate(const std::vector<double>& values) const;
    bool isConstant() const { return names_.empty(); }

private:
    enum class Op : unsigned char {
        Number,
        Name,
        Neg,
        Add,
        Sub,
        Mul,
        Div,
        Pow,
        Min,
        Max,
        Floor,
        Ceil,
        Round,
        Abs,
        Clamp
    };
    struct Instr {
        Op op = Op::Number;
        double number = 0.0;
        std::size_t name = 0;
    };
    friend class FormulaParser;
    std::string text_;
    std::vector<Instr> code_; // postfix
    std::vector<std::string> names_;
};

} // namespace obskur::rpg
