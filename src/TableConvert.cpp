// SPDX-License-Identifier: MIT
#include "TableConvert.h"
#include <istream>
#include <ostream>
#include <stdexcept>

namespace Listi {
void ConvertTable(std::istream& input, std::ostream& output, TableDirection direction)
{
    const char from = direction == TableDirection::CsvToTsv ? ',' : '\t';
    const char to = from == ',' ? '\t' : ',';
    enum class State { Start, Plain, Quoted, AfterQuote };
    State state = State::Start;
    bool afterSeparator = false;
    auto emit = [&](char c) {
        if (!output.put(c))
            throw std::runtime_error("Table output write failed");
    };
    auto finishField = [&] {
        if (state == State::Start)
            emit('"'); // Empty field had no opening output quote yet.
        emit('"');
        state = State::Start;
    };

    char c;
    while (input.get(c)) {
        if (c == '\0')
            throw std::runtime_error("NUL in table text");
        if (state == State::Quoted) {
            if (c == '"')
                state = State::AfterQuote;
            else
                emit(c);
        } else if (c == from) {
            finishField();
            emit(to);
            afterSeparator = true;
        } else if (c == '\r' || c == '\n') {
            if (c == '\r' && (!input.get(c) || c != '\n'))
                throw std::runtime_error("Expected LF after CR outside quoted field");
            if (state != State::Start || afterSeparator)
                finishField();
            emit('\n');
            afterSeparator = false;
        } else if (state == State::AfterQuote) {
            if (c != '"')
                throw std::runtime_error("Unexpected character after closing quote");
            emit('"');
            emit('"');
            state = State::Quoted;
        } else if (state == State::Start) {
            emit('"');
            state = c == '"' ? State::Quoted : State::Plain;
            if (state == State::Plain)
                emit(c);
        } else {
            if (c == '"')
                throw std::runtime_error("Unexpected quote in unquoted field");
            emit(c);
        }
    }
    if (input.bad() || !input.eof())
        throw std::runtime_error("Table input read failed");
    if (state == State::Quoted)
        throw std::runtime_error("Unclosed quoted field");
    if (state != State::Start || afterSeparator)
        finishField();
}
}
