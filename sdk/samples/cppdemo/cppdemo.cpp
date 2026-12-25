// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file cppdemo.cpp
 * @brief C++ on DOS64, a part at a time: classes, templates, the standard library's containers, strings and streams,
 * exceptions and RTTI.
 *
 * Each part shows what it does and checks it; CPPDEMO ends with the number of checks that failed as its exit code, 0
 * when everything worked. It writes CPPDEMO.TXT in the current directory, reads it back and deletes it.
 */

#include <algorithm>
#include <array>
#include <cctype>
#include <concepts>
#include <cstdio>
#include <deque>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeinfo>
#include <unordered_map>
#include <vector>

namespace
{

int failures = 0;

/** A check: shows what was expected and counts it when it was not so. */
void check(bool ok, std::string_view what)
{
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << '\n';
    failures += !ok;
}

void part(std::string_view title) { std::cout << '\n' << title << '\n' << std::string(title.size(), '-') << '\n'; }

// ----- Classes

/** An abstract class: what every shape can say, its area and its name, and a count of the shapes alive. */
class Shape
{
public:
    Shape() { ++alive; }

    Shape(const Shape &) { ++alive; }

    virtual ~Shape() { --alive; }

    virtual double      area() const = 0;
    virtual std::string name() const = 0;

    static int alive;
};

int Shape::alive = 0;

class Circle : public Shape
{
public:
    explicit Circle(double radius) : radius(radius) {}

    double area() const override { return 3.14159265358979 * radius * radius; }

    std::string name() const override { return "circle"; }

private:
    double radius;
};

class Rectangle : public Shape
{
public:
    Rectangle(double width, double height) : width(width), height(height) {}

    double area() const override { return width * height; }

    std::string name() const override { return "rectangle"; }

protected:
    double width, height;
};

/** A square is a rectangle whose sides are equal: it inherits the area and changes the name. */
class Square : public Rectangle
{
public:
    explicit Square(double side) : Rectangle(side, side) {}

    std::string name() const override { return "square"; }
};

/** A value class with its operators: an amount of money in cents, added, compared and written as dollars. */
class Money
{
public:
    constexpr explicit Money(long cents = 0) : cents(cents) {}

    Money operator+(Money other) const { return Money(cents + other.cents); }

    Money operator*(int times) const { return Money(cents * times); }

    auto operator<=>(const Money &) const = default;  // ==, <, > and the others, member by member.

    friend std::ostream &operator<<(std::ostream &out, Money m)
    {
        return out << '$' << m.cents / 100 << '.' << std::setw(2) << std::setfill('0') << m.cents % 100
                   << std::setfill(' ');
    }

private:
    long cents;
};

void classes()
{
    part("Classes");

    {
        // Shapes owned by unique_ptr, called through the base class: each its own area() and name().
        std::vector<std::unique_ptr<Shape>> shapes;

        shapes.push_back(std::make_unique<Circle>(1.0));
        shapes.push_back(std::make_unique<Rectangle>(2.0, 3.0));
        shapes.push_back(std::make_unique<Square>(4.0));

        double total = 0;

        for(const auto &s : shapes)
        {
            std::cout << "  a " << std::left << std::setw(10) << s->name() << std::right << " of area " << std::fixed
                      << std::setprecision(2) << s->area() << '\n';
            total += s->area();
        }

        check(Shape::alive == 3, "three shapes alive");
        check(total > 25.14 && total < 25.15, "their areas add up to 25.14");
    }

    check(Shape::alive == 0, "and none once their vector is gone: the virtual destructor ran for each");

    Money price(1999), postage(450);

    std::cout << "  " << price << " three times and " << postage << " is " << price * 3 + postage << '\n';
    check(price * 3 + postage == Money(6447), "operators: $19.99 * 3 + $4.50 == $64.47");
    check(postage < price, "operator<=>: $4.50 < $19.99");
}

// ----- Templates

/** A class template: a stack of at most N elements of type T, in an array of its own. */
template <typename T, std::size_t N>
class Stack
{
public:
    void push(const T &value)
    {
        if(count == N) throw std::length_error("the stack is full");

        items[count++] = value;
    }

    T pop()
    {
        if(count == 0) throw std::out_of_range("the stack is empty");

        return items[--count];
    }

    std::size_t size() const { return count; }

private:
    std::array<T, N> items{};
    std::size_t      count = 0;
};

/** A function template, limited by a concept to the types that can be compared with <. */
template <std::totally_ordered T>
const T &largest(const T &a, const T &b)
{ return a < b ? b : a; }

/** A variadic template: the sum of any number of arguments, folded over +. */
template <typename... Ts>
auto sum(Ts... values)
{ return (values + ...); }

/** A template and its specialisation: what a type is called, with a word of its own for strings. */
template <typename T>
std::string describe(const T &value)
{
    std::ostringstream out;

    out << "the value " << value;
    return out.str();
}

template <>
std::string describe(const std::string &value)
{ return "the string \"" + value + "\""; }

void templates()
{
    part("Templates");

    Stack<int, 4> numbers;

    for(int i = 1; i <= 4; i++) numbers.push(i * i);

    std::cout << "  popped " << numbers.pop() << " and " << numbers.pop() << " from a Stack<int, 4>\n";
    check(numbers.size() == 2, "Stack<int, 4> holds 2 after 4 pushes and 2 pops");

    Stack<std::string, 2> words;

    words.push("first");
    words.push("second");

    bool full = false;

    try
    {
        words.push("third");
    }
    catch(const std::length_error &)
    {
        full = true;
    }

    check(full, "Stack<std::string, 2> throws when a third is pushed");
    check(largest(3, 7) == 7 && largest(std::string("pear"), std::string("apple")) == "pear",
          "largest() of ints and of strings");
    check(sum(1, 2, 3, 4.5) == 10.5, "sum(1, 2, 3, 4.5) == 10.5, its type that of int + double");
    std::cout << "  " << describe(42) << ", " << describe(std::string("DOS64")) << '\n';
    check(describe(std::string("x")) == "the string \"x\"", "the specialisation for strings");
}

// ----- Containers

void containers()
{
    part("Containers");

    std::vector<int> v{5, 3, 9, 1, 7};

    std::sort(v.begin(), v.end());
    check(v == std::vector<int>{1, 3, 5, 7, 9}, "vector sorted");
    check(std::accumulate(v.begin(), v.end(), 0) == 25, "accumulate adds it up to 25");

    std::list<std::string> queue{"b", "c"};

    queue.push_front("a");
    queue.remove("b");
    check((queue == std::list<std::string>{"a", "c"}), "list: push_front and remove");

    std::deque<int> d;

    for(int i = 0; i < 5; i++) i % 2 ? d.push_back(i) : d.push_front(i);

    check((d == std::deque<int>{4, 2, 0, 1, 3}), "deque grown at both ends");

    // A map keeps its keys sorted; an unordered_map hashes them.
    std::map<std::string, int> ages{
        {  "Ada", 36},
        { "Alan", 41},
        {"Grace", 85}
    };
    std::unordered_map<std::string, int> lengths;

    for(const auto &[name, age] : ages)
    {
        std::cout << "  " << std::setw(6) << std::left << name << std::right << age << '\n';
        lengths[name] = static_cast<int>(name.size());
    }

    check(ages.begin()->first == "Ada" && lengths.at("Grace") == 5, "map in order, unordered_map by key");

    std::set<char> letters;

    for(char c : std::string_view("mississippi")) letters.insert(c);

    check(letters.size() == 4 && *letters.begin() == 'i', "set: mississippi has 4 letters, i the first");

    auto big = std::find_if(v.begin(), v.end(), [](int n) { return n > 4; });

    check(big != v.end() && *big == 5, "find_if with a lambda: the first over 4 is 5");
}

// ----- Strings

void strings()
{
    part("Strings");

    std::string text = "The quick brown fox";

    text.replace(text.find("quick"), 5, "slow");
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::toupper(c); });
    std::cout << "  " << text << '\n';
    check(text == "THE SLOW BROWN FOX", "find, replace and upper case");

    std::string_view view(text);

    check(view.substr(4, 4) == "SLOW" && view.starts_with("THE"), "string_view: substr and starts_with");
    check(std::stoi("1234") + 1 == 1235 && std::to_string(3.5).starts_with("3.5"), "stoi and to_string");
}

// ----- Streams

void streams()
{
    part("Streams");

    std::ostringstream out;

    out << std::hex << std::uppercase << 48879 << ' ' << std::dec << std::setw(6) << std::setfill('*') << 42 << ' '
        << std::fixed << std::setprecision(3) << 2.0 / 3;
    std::cout << "  " << out.str() << '\n';
    check(out.str() == "BEEF ****42 0.667", "ostringstream with hex, setw, setfill and setprecision");

    // Reading numbers and words back from a string.
    std::istringstream in("7 dice 3.25");
    int                count;
    std::string        word;
    double             value;

    in >> count >> word >> value;
    check(count == 7 && word == "dice" && value == 3.25, "istringstream reads an int, a word and a double");

    // A file written with ofstream and read back a line at a time with ifstream.
    {
        std::ofstream file("CPPDEMO.TXT");

        for(int i = 1; i <= 3; i++) file << "Line " << i << '\n';
    }

    std::ifstream            file("CPPDEMO.TXT");
    std::vector<std::string> lines;

    for(std::string line; std::getline(file, line);) lines.push_back(line);

    file.close();
    std::remove("CPPDEMO.TXT");
    check(lines.size() == 3 && lines[2] == "Line 3", "CPPDEMO.TXT written, read back line by line, and deleted");
}

// ----- Exceptions

/** An exception class of the program's own, derived from the standard library's. */
class DemoError : public std::runtime_error
{
public:
    DemoError(const std::string &what, int code) : std::runtime_error(what), code(code) {}

    int code;
};

/** Counts the guards alive: their destructors run as an exception goes through their frames. */
struct Guard
{
    static int alive;

    Guard() { ++alive; }

    ~Guard() { --alive; }
};

int Guard::alive = 0;

void deep(int level)
{
    Guard guard;

    if(level == 0) throw DemoError("thrown four calls down", 7);

    deep(level - 1);
}

void exceptions()
{
    part("Exceptions");

    try
    {
        deep(3);
    }
    catch(const std::exception &e)  // Caught by its base class...
    {
        std::cout << "  caught: " << e.what() << '\n';
        check(Guard::alive == 0, "every frame's guard destroyed on the way up");

        // ...and its own class found again by RTTI.
        auto *demo = dynamic_cast<const DemoError *>(&e);

        check(demo && demo->code == 7, "the exception is a DemoError with code 7");
    }

    bool caught = false;

    try
    {
        try
        {
            (void)std::vector<int>{1, 2, 3}.at(10);
        }
        catch(const std::out_of_range &)
        {
            throw;  // Thrown on, as it is.
        }
    }
    catch(const std::logic_error &)
    {
        caught = true;
        std::cout << "  vector::at(10) threw std::out_of_range, thrown on and caught as std::logic_error\n";
    }

    check(caught, "a rethrown exception caught by its base class");
}

// ----- RTTI

void rtti()
{
    part("RTTI");

    Circle    circle(1);
    Square    square(2);
    Rectangle rectangle(1, 2);
    Shape    *shapes[] = {&circle, &square, &rectangle};

    for(Shape *s : shapes)
    {
        // typeid of the object a pointer points to: its class, found at run time through its vtable.
        bool is_rectangle = dynamic_cast<Rectangle *>(s) != nullptr;

        std::cout << "  a " << std::left << std::setw(10) << s->name() << std::right << " typeid name " << std::setw(12)
                  << typeid(*s).name() << (is_rectangle ? "  a Rectangle, by dynamic_cast" : "") << '\n';
    }

    check(typeid(*shapes[0]) == typeid(Circle), "typeid(*shape) == typeid(Circle)");
    check(typeid(*shapes[1]) != typeid(Rectangle), "a Square's typeid is not a Rectangle's");
    check(dynamic_cast<Rectangle *>(shapes[1]) != nullptr, "but dynamic_cast makes a Square a Rectangle");
    check(dynamic_cast<Circle *>(shapes[2]) == nullptr, "and refuses to make a Rectangle a Circle");

    try
    {
        (void)dynamic_cast<Circle &>(*shapes[1]);
        check(false, "dynamic_cast of a reference throws std::bad_cast");
    }
    catch(const std::bad_cast &)
    {
        check(true, "dynamic_cast of a reference throws std::bad_cast");
    }
}

}  // namespace

int main()
{
    std::cout << "CPPDEMO: C++ on DOS64\n";

    classes();
    templates();
    containers();
    strings();
    streams();
    exceptions();
    rtti();

    std::cout << '\n' << (failures ? "Some checks failed: " : "Every check passed: ") << failures << " failed\n";

    return failures;
}