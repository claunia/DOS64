// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file wordfreq.cpp
 * @brief C++ on DOS64: the words of text files counted and the commonest shown, with <filesystem> finding the files,
 * <fstream> reading them, containers and algorithms counting and sorting, and exceptions for what goes wrong.
 *
 * WORDFREQ [file or directory...] counts the words of the files given, or of every file of the directories given;
 * without any, of the current directory's .C, .CPP and .TXT files.
 */

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{

/** Counts the words of a file into @p counts: runs of letters, in lower case. Throws when it cannot be read. */
std::size_t count_words(const fs::path &file, std::map<std::string, std::size_t> &counts)
{
    std::ifstream in(file);

    if(!in) throw std::runtime_error("cannot read " + file.string());

    std::size_t words = 0;
    std::string word;
    char        c;

    auto finish = [&]
    {
        if(word.empty()) return;

        counts[word]++;
        words++;
        word.clear();
    };

    while(in.get(c))
        if(std::isalpha(static_cast<unsigned char>(c)))
            word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else
            finish();

    finish();

    return words;
}

/** The files to read: those named, the files of the directories named, or the current directory's sources. */
std::vector<fs::path> files_of(int argc, char **argv)
{
    std::vector<fs::path> files;

    auto take_directory = [&](const fs::path &directory, bool sources_only)
    {
        for(const auto &entry : fs::directory_iterator(directory))
        {
            if(!entry.is_regular_file()) continue;

            // DOS names have no case: the extension is compared in upper case.
            std::string extension = entry.path().extension().string();

            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char x) { return static_cast<char>(std::toupper(x)); });

            if(!sources_only || extension == ".C" || extension == ".CPP" || extension == ".TXT")
                files.push_back(entry.path());
        }
    };

    if(argc < 2) take_directory(fs::current_path(), true);

    for(int i = 1; i < argc; i++)
        if(fs::is_directory(argv[i]))
            take_directory(argv[i], false);
        else
            files.emplace_back(argv[i]);

    std::sort(files.begin(), files.end());

    return files;
}

}  // namespace

int main(int argc, char **argv)
{
    std::map<std::string, std::size_t> counts;
    std::size_t                        total = 0;

    try
    {
        for(const auto &file : files_of(argc, argv))
        {
            std::size_t words = count_words(file, counts);

            std::cout << std::setw(7) << words << " words in " << file.filename().string() << '\n';
            total += words;
        }
    }
    catch(const std::exception &e)
    {
        // A file that cannot be read, and a directory that does not exist, which <filesystem> throws for.
        std::cerr << "WORDFREQ: " << e.what() << '\n';
        return 1;
    }

    // The commonest first, and words counted as often in alphabetical order.
    std::vector<std::pair<std::string, std::size_t>> sorted(counts.begin(), counts.end());

    std::stable_sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.second > b.second; });

    std::cout << total << " words, " << counts.size() << " different. The commonest:\n";

    for(std::size_t i = 0; i < sorted.size() && i < 15; i++)
        std::cout << std::setw(7) << sorted[i].second << "  " << sorted[i].first << '\n';

    return 0;
}