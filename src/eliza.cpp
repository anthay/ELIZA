/*  This is a recreation of Joseph Weizenbaum's 1966 ELIZA. The code was
    written from scratch originally using only the description in the
    Weizenbaum's paper on page 36 of the January 1966 edition of
    Communications of the ACM as a guide.

    If given the same S-expression-like script from the appendix of that
    paper, and given the same prompt text, the conversation it generates
    is identical to the conversation shown in the paper.

    I made this for my amusement and hereby place it in the public domain
    or, if you prefer, I release it under either CC0 1.0 Universal or the
    MIT License.
    
    Anthony Hay, 2021, Devon, UK
    https://github.com/anthay/ELIZA


    Update: In April 2021 Jeff Shrager obtained a listing of ELIZA from
    Weizenbaum's MIT archive. In May 2021 he got permission from
    Weizenbaum's estate to open source the code under CC0 1.0. Seeing
    his original code clarified some behavior that was not fully
    documented in the CACM paper. (Although the listing was not dated
    and appears to differ from the functionality described in the CACM
    paper.) I made changes to this code to reflect what I learned. These
    changes are documented in the code.
    Anthony Hay, 2022, Devon, UK

    Update: In April 2022 Jeff Shrager located the source code to SLIP,
    including the HASH function. I made hash used in this code use the
    same algorithm.

    Note: In the code below there are occasional references to
    Joseph Weizenbaum's 1966 CACM article. A reference like
    [page X (Y)] refers to paragraph Y on page X of that publication.
    There are also references to the original MAD-SLIP ELIZA code running
    on a CTSS/7094 emulator available in Rupert Lane's repository
    https://github.com/rupertl/eliza-ctss. (Note that this version
    of the original MAD-SLIP code, which is on a printout dated
    "030665" (presumably 6 March 1965), is missing features described
    in the 1966 CACM paper, such as the keyword stack.)

*/


#ifdef SUPPORT_SERIAL_IO
#include "serial_io.h"
#endif

#include <iostream>
#include <fstream>
#include <string>
#include <sstream>
#include <chrono>
#include <ctime>
#include <cassert>
#include <vector>
#include <memory>
#include <map>
#include <algorithm>
#include <deque>
#include <cctype>
#include <thread>
#include <array>
#include <cstdint>
#include <locale>
#include <iomanip>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>


/*  Wiezenbaum wrote ELIZA in a language called MAD-SLIP.

    He also developed SLIP ("Symmetric List Processor"),
    a library of functions used to manipulate doubly-linked
    lists of cells, where a cell may contain either a datum
    or a reference to another list.

    This code doesn't use SLIP. The type stringlist is
    used where the original ELIZA might have used a SLIP
    list. (stringlist is not equivalent to a SLIP list.) */
using stringlist = std::deque<std::string>;


// (needed for unit test purposes only)
std::ostream & operator<<(std::ostream & os, const stringlist & list)
{
    os << '(';
    for (auto s : list)
        os << '"' << s << '"' << ' ';
    os << ')';
    return os;
}


namespace micro_test_library {

    /*  Define test functions with DEF_TEST_FUNC(test_func).
        Use TEST_EQUAL(value, expected_value) to test expected outcomes.
        Execute all test functions with RUN_TESTS(). */


unsigned test_count;      // total number of tests executed
unsigned fault_count;     // total number of tests that fail
std::vector<void (*)()> test_routines; // list of all test routines


// write a message to std::cout if !(value == expected_value)
template<typename A, typename B>
void test_equal(const A & value, const B & expected_value,
    const char * filename, const size_t line_num, const char * /*function_name*/)
{
    ++test_count;
    if (!(value == expected_value)) {
        ++fault_count;
        // e.g. eliza.cpp(2025) : test failed '1 == 2'
        std::cout
            << filename << '(' << line_num
            << ") : test failed '" << value
            << " == " << expected_value
            << "'\n";
    }
}


// register a test function; return an arbitrary value
size_t add_test(void (*f)())
{
    test_routines.push_back(f);
    return test_routines.size();
}


// run all registered tests
void run_tests()
{
    for (auto & t : test_routines)
        t();
    if (fault_count)
        std::cout << fault_count << " total failures\n";
}


// write a message to std::cout if !(value == expected_value)
#define TEST_EQUAL(value, expected_value)                   \
{                                                           \
    micro_test_library::test_equal(value, expected_value,   \
        __FILE__, __LINE__, __FUNCTION__);                  \
}


// To allow test code to be placed nearby code being tested, test functions
// may be defined with this macro. All such functions may then be called
// with one call to RUN_TESTS(). Each test function must have a unique name.
#define DEF_TEST_FUNC(test_func)                                         \
void test_func();                                                        \
size_t micro_test_##test_func = micro_test_library::add_test(test_func); \
void test_func()


// execute all the DEF_TEST_FUNC defined functions
#define RUN_TESTS() micro_test_library::run_tests()

} //namespace micro_test_library


// remove front element of given container and return it
template<typename T>
auto pop_front(T & container)
{
    assert(!container.empty());
    auto v(container.front());
    container.pop_front();
    return v;
}


// pop_front() specialised for std::string
template<>
auto pop_front(std::string & container)
{
    assert(!container.empty());
    auto v(container.front());
    container.erase(0, 1);
    return v;
}


// return given string s in uppercase
std::string to_upper(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); }
    );
    return s;
}


// return given string s split into a list of "words"; space delimits words
// e.g. split("one   two, three.") -> ["one", "two,", "three."]
stringlist split(const std::string & s)
{
    stringlist result;
    std::string word;
    for (auto ch : s) {
        if (ch == ' ') {
            if (!word.empty()) {
                result.push_back(word);
                word.clear();
            }
        }
        else
            word.push_back(ch);
    }
    if (!word.empty())
        result.push_back(word);
    return result;
}


DEF_TEST_FUNC(split_test)
{
    const stringlist r1{ "one", "two,", "three,,", "don't." };
    TEST_EQUAL(split("one   two, three,, don't."), r1);
    TEST_EQUAL(split(" one two, three,, don't. "), r1);
}


// return given words joined into one space separated string
// e.g. join(["one", "two", "", "3"]) -> "one two 3"
std::string join(const stringlist & words)
{
    std::string result;
    for (const auto & word : words) {
        if (!word.empty()) {
            if (!result.empty())
                result += ' ';
            result += word;
        }
    }
    return result;
}


DEF_TEST_FUNC(join_test)
{
    TEST_EQUAL(join({  }), "");
    TEST_EQUAL(join({ "ELIZA" }), "ELIZA");
    TEST_EQUAL(join({ "one", "two", "", "3" }), "one two 3");
    // There is currently no requirement that commas and periods
    // be attached to preceding words because in this code join()
    // is never called upon to do this.
    // TEST_EQUAL(join({ "one", ",", "two" }), "one, two");
}



//////// //       //// ////////    ///    //        ///////   //////   ////  //////  
//       //        //       //    // //   //       //     // //    //   //  //    // 
//       //        //      //    //   //  //       //     // //         //  //       
//////   //        //     //    //     // //       //     // //   ////  //  //       
//       //        //    //     ///////// //       //     // //    //   //  //       
//       //        //   //      //     // //       //     // //    //   //  //    // 
//////// //////// //// //////// //     // ////////  ///////   //////   ////  //////  


namespace elizalogic {

// map tag word -> associated words
// e.g. "BELIEF" -> ("BELIEVE" "FEEL" "THINK" "WISH")
using tagmap = std::map<std::string, stringlist>;


constexpr unsigned char hollerith_undefined = 0xFFu; // (must be > 63)

// This table maps ordinary character code units to their Hollerith
// encoding, or hollerith_undefined if that character does not exist
// in the Hollerith character set.
const std::array<unsigned char, 256> hollerith_encoding{ []{

    /*  "The 7090 BCD character codes are given in the accompanying table.
        Six bits are used for each character. [...] The code is generally
        termed binary-coded-decimal or BCD. For compactness, the codes are
        generally expressed as 2-digit octal numbers, as in the table. The
        term Hollerith is used synonomously with BCD." [1]

        The following array is derived from the above mentioned table, with
        one exception: BCD code 14 (octal) is a single quote (prime), not a
        double quote. See [2].

        The Hollerith code is the table offset. 0 means unused code.

        [1] Philip M. Sherman
            Programming and Coding the IBM 709-7090-7094 Computers
            John Wiley and Sons, 1963
            Page 62
        [2] University of Michigan Executive System for the IBM 7090 Computer
            September 1964
            In section THE UNIVERSITY OF MICHIGAN MONITOR
            APPENDIX 2, page 30, TABLE OF BCD--OCTAL EQUIVALENTS
            (Available online from Google Books. Search for PRIME.) */
    static constexpr unsigned char bcd[64] = {
        '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 0, '=', '\'', 0, 0, 0,
        '+', 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 0, '.', ')',  0, 0, 0,
        '-', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 0, '$', '*',  0, 0, 0,
        ' ', '/', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', 0, ',', '(',  0, 0, 0
    };

    static_assert(std::numeric_limits<unsigned char>::max() == 255);
    std::array<unsigned char, 256> to_bcd;
    to_bcd.fill(hollerith_undefined);
    for (unsigned char c = 0; c < 64; ++c)
        if (bcd[c])
            to_bcd[bcd[c]] = c;
    return to_bcd;
}() };


// return true iff given c is in the Hollerith character set
// ('iff' is short for 'if and only if')
bool hollerith_defined(char c)
{
    static_assert(std::numeric_limits<unsigned char>::min() == 0);
    static_assert(std::numeric_limits<unsigned char>::max() == std::size(hollerith_encoding) - 1);
    const unsigned char uc{ static_cast<unsigned char>(c) };
    return hollerith_encoding[uc] != hollerith_undefined;
}


// return the given UTF-8 encoded string as a UTF-32 encoded string
std::u32string utf8_to_utf32(const std::string & utf8_string)
{
    std::u32string s;

    const size_t len = utf8_string.size();
    for (size_t i = 0; i < len; ) {
        uint32_t c32 = 0;
        size_t trailing = 0;
        unsigned char c = utf8_string[i++];

        if ((c & 0x80) == 0x00) {
            c32 = static_cast<uint32_t>(c);
            // no trailing bytes
        }
        else if ((c & 0xE0) == 0xC0) {
            c32 = static_cast<uint32_t>(c - 0xC0);
            trailing = 1;
        }
        else if ((c & 0xF0) == 0xE0) {
            c32 = static_cast<uint32_t>(c - 0xE0);
            trailing = 2;
        }
        else if ((c & 0xF8) == 0xF0) {
            c32 = static_cast<uint32_t>(c - 0xF0);
            trailing = 3;
        }
        else if ((c & 0xFC) == 0xF8) {
            c32 = static_cast<uint32_t>(c - 0xF8);
            trailing = 4;
        }
        else if ((c & 0xFE) == 0xFC) {
            c32 = static_cast<uint32_t>(c - 0xFC);
            trailing = 5;
        }
        else
            throw std::runtime_error("utf8_to_utf32: invalid lead byte");

        if (trailing > len - i)
            throw std::runtime_error("utf8_to_utf32: missing trail byte");

        while (trailing--) {
            c = utf8_string[i++];
            if ((c & 0xC0) != 0x80)
                throw std::runtime_error("utf8_to_utf32: invalid trail byte");
            c32 <<= 6;
            c32 |= static_cast<uint32_t>(c & 0x3F);
        }

        s += c32;
    }

    return s;
}


// return the given UTF-32 code point as a UTF-8 encoded string
std::string utf32_to_utf8(const uint32_t c32)
{
    std::string result;
    if (c32 <= 0x7F) {
        result += static_cast<char>(c32);                           // 0xxxxxxx
    }
    else if (c32 <= 0x7FF) {
        result += static_cast<char>(0xC0 | (c32 >> 6));             // 110xxxxx
        result += static_cast<char>(0x80 | (c32 & 0x3F));           // 10xxxxxx
    }
    else if (c32 <= 0xFFFF) {
        result += static_cast<char>(0xE0 | (c32 >> 12));            // 1110xxxx
        result += static_cast<char>(0x80 | ((c32 >> 6) & 0x3F));    // 10xxxxxx
        result += static_cast<char>(0x80 | (c32 & 0x3F));           // 10xxxxxx
    }
    else if (c32 <= 0x10FFFF) {
        result += static_cast<char>(0xF0 | (c32 >> 18));            // 11110xxx
        result += static_cast<char>(0x80 | ((c32 >> 12) & 0x3F));   // 10xxxxxx
        result += static_cast<char>(0x80 | ((c32 >> 6) & 0x3F));    // 10xxxxxx
        result += static_cast<char>(0x80 | (c32 & 0x3F));           // 10xxxxxx
    }
    else
        throw std::runtime_error("utf32_to_utf8: invalid UTF-32 value");
    return result;
}


// Return the UTF-32 code point that represents the uppercase equivalent of
// the given UTF-32 code point. If there is no uppercase equivalent, the given
// code point is returned unchanged.
// Works only for characters, upper and lower, that are represented by a
// single code point.
uint32_t uppercase_utf32(const uint32_t c32)
{
    if (c32 < 0x80) {
        // ASCII is likely to be common, and is special case that can be done quickly
        if ('a' <= c32 and c32 <= 'z')
            return c32 - 0x20;
        return c32;
    }

    // From Unicode 16.0.0 table https://www.unicode.org/Public/16.0.0/ucd/UnicodeData.txt
    // Accessed 25 November 2026.
    constexpr uint32_t lower_upper[] =
    {
        // Pairs of lowercase and corresponding uppercase code points, sorted by lowercase code point.

      /*0x000061, 0x000041,    0x000062, 0x000042,    0x000063, 0x000043,    0x000064, 0x000044,
        0x000065, 0x000045,    0x000066, 0x000046,    0x000067, 0x000047,    0x000068, 0x000048,
        0x000069, 0x000049,    0x00006A, 0x00004A,    0x00006B, 0x00004B,    0x00006C, 0x00004C,
        0x00006D, 0x00004D,    0x00006E, 0x00004E,    0x00006F, 0x00004F,    0x000070, 0x000050,
        0x000071, 0x000051,    0x000072, 0x000052,    0x000073, 0x000053,    0x000074, 0x000054,
        0x000075, 0x000055,    0x000076, 0x000056,    0x000077, 0x000057,    0x000078, 0x000058,
        0x000079, 0x000059,    0x00007A, 0x00005A, - see ASCII special case above */

                                                      0x0000B5, 0x00039C,    0x0000E0, 0x0000C0,
        0x0000E1, 0x0000C1,    0x0000E2, 0x0000C2,    0x0000E3, 0x0000C3,    0x0000E4, 0x0000C4,
        0x0000E5, 0x0000C5,    0x0000E6, 0x0000C6,    0x0000E7, 0x0000C7,    0x0000E8, 0x0000C8,
        0x0000E9, 0x0000C9,    0x0000EA, 0x0000CA,    0x0000EB, 0x0000CB,    0x0000EC, 0x0000CC,
        0x0000ED, 0x0000CD,    0x0000EE, 0x0000CE,    0x0000EF, 0x0000CF,    0x0000F0, 0x0000D0,
        0x0000F1, 0x0000D1,    0x0000F2, 0x0000D2,    0x0000F3, 0x0000D3,    0x0000F4, 0x0000D4,
        0x0000F5, 0x0000D5,    0x0000F6, 0x0000D6,    0x0000F8, 0x0000D8,    0x0000F9, 0x0000D9,
        0x0000FA, 0x0000DA,    0x0000FB, 0x0000DB,    0x0000FC, 0x0000DC,    0x0000FD, 0x0000DD,
        0x0000FE, 0x0000DE,    0x0000FF, 0x000178,    0x000101, 0x000100,    0x000103, 0x000102,
        0x000105, 0x000104,    0x000107, 0x000106,    0x000109, 0x000108,    0x00010B, 0x00010A,
        0x00010D, 0x00010C,    0x00010F, 0x00010E,    0x000111, 0x000110,    0x000113, 0x000112,
        0x000115, 0x000114,    0x000117, 0x000116,    0x000119, 0x000118,    0x00011B, 0x00011A,
        0x00011D, 0x00011C,    0x00011F, 0x00011E,    0x000121, 0x000120,    0x000123, 0x000122,
        0x000125, 0x000124,    0x000127, 0x000126,    0x000129, 0x000128,    0x00012B, 0x00012A,
        0x00012D, 0x00012C,    0x00012F, 0x00012E,    0x000131, 0x000049,    0x000133, 0x000132,
        0x000135, 0x000134,    0x000137, 0x000136,    0x00013A, 0x000139,    0x00013C, 0x00013B,
        0x00013E, 0x00013D,    0x000140, 0x00013F,    0x000142, 0x000141,    0x000144, 0x000143,
        0x000146, 0x000145,    0x000148, 0x000147,    0x00014B, 0x00014A,    0x00014D, 0x00014C,
        0x00014F, 0x00014E,    0x000151, 0x000150,    0x000153, 0x000152,    0x000155, 0x000154,
        0x000157, 0x000156,    0x000159, 0x000158,    0x00015B, 0x00015A,    0x00015D, 0x00015C,
        0x00015F, 0x00015E,    0x000161, 0x000160,    0x000163, 0x000162,    0x000165, 0x000164,
        0x000167, 0x000166,    0x000169, 0x000168,    0x00016B, 0x00016A,    0x00016D, 0x00016C,
        0x00016F, 0x00016E,    0x000171, 0x000170,    0x000173, 0x000172,    0x000175, 0x000174,
        0x000177, 0x000176,    0x00017A, 0x000179,    0x00017C, 0x00017B,    0x00017E, 0x00017D,
        0x00017F, 0x000053,    0x000180, 0x000243,    0x000183, 0x000182,    0x000185, 0x000184,
        0x000188, 0x000187,    0x00018C, 0x00018B,    0x000192, 0x000191,    0x000195, 0x0001F6,
        0x000199, 0x000198,    0x00019A, 0x00023D,    0x00019B, 0x00A7DC,    0x00019E, 0x000220,
        0x0001A1, 0x0001A0,    0x0001A3, 0x0001A2,    0x0001A5, 0x0001A4,    0x0001A8, 0x0001A7,
        0x0001AD, 0x0001AC,    0x0001B0, 0x0001AF,    0x0001B4, 0x0001B3,    0x0001B6, 0x0001B5,
        0x0001B9, 0x0001B8,    0x0001BD, 0x0001BC,    0x0001BF, 0x0001F7,    0x0001C5, 0x0001C4,
        0x0001C6, 0x0001C4,    0x0001C8, 0x0001C7,    0x0001C9, 0x0001C7,    0x0001CB, 0x0001CA,
        0x0001CC, 0x0001CA,    0x0001CE, 0x0001CD,    0x0001D0, 0x0001CF,    0x0001D2, 0x0001D1,
        0x0001D4, 0x0001D3,    0x0001D6, 0x0001D5,    0x0001D8, 0x0001D7,    0x0001DA, 0x0001D9,
        0x0001DC, 0x0001DB,    0x0001DD, 0x00018E,    0x0001DF, 0x0001DE,    0x0001E1, 0x0001E0,
        0x0001E3, 0x0001E2,    0x0001E5, 0x0001E4,    0x0001E7, 0x0001E6,    0x0001E9, 0x0001E8,
        0x0001EB, 0x0001EA,    0x0001ED, 0x0001EC,    0x0001EF, 0x0001EE,    0x0001F2, 0x0001F1,
        0x0001F3, 0x0001F1,    0x0001F5, 0x0001F4,    0x0001F9, 0x0001F8,    0x0001FB, 0x0001FA,
        0x0001FD, 0x0001FC,    0x0001FF, 0x0001FE,    0x000201, 0x000200,    0x000203, 0x000202,
        0x000205, 0x000204,    0x000207, 0x000206,    0x000209, 0x000208,    0x00020B, 0x00020A,
        0x00020D, 0x00020C,    0x00020F, 0x00020E,    0x000211, 0x000210,    0x000213, 0x000212,
        0x000215, 0x000214,    0x000217, 0x000216,    0x000219, 0x000218,    0x00021B, 0x00021A,
        0x00021D, 0x00021C,    0x00021F, 0x00021E,    0x000223, 0x000222,    0x000225, 0x000224,
        0x000227, 0x000226,    0x000229, 0x000228,    0x00022B, 0x00022A,    0x00022D, 0x00022C,
        0x00022F, 0x00022E,    0x000231, 0x000230,    0x000233, 0x000232,    0x00023C, 0x00023B,
        0x00023F, 0x002C7E,    0x000240, 0x002C7F,    0x000242, 0x000241,    0x000247, 0x000246,
        0x000249, 0x000248,    0x00024B, 0x00024A,    0x00024D, 0x00024C,    0x00024F, 0x00024E,
        0x000250, 0x002C6F,    0x000251, 0x002C6D,    0x000252, 0x002C70,    0x000253, 0x000181,
        0x000254, 0x000186,    0x000256, 0x000189,    0x000257, 0x00018A,    0x000259, 0x00018F,
        0x00025B, 0x000190,    0x00025C, 0x00A7AB,    0x000260, 0x000193,    0x000261, 0x00A7AC,
        0x000263, 0x000194,    0x000264, 0x00A7CB,    0x000265, 0x00A78D,    0x000266, 0x00A7AA,
        0x000268, 0x000197,    0x000269, 0x000196,    0x00026A, 0x00A7AE,    0x00026B, 0x002C62,
        0x00026C, 0x00A7AD,    0x00026F, 0x00019C,    0x000271, 0x002C6E,    0x000272, 0x00019D,
        0x000275, 0x00019F,    0x00027D, 0x002C64,    0x000280, 0x0001A6,    0x000282, 0x00A7C5,
        0x000283, 0x0001A9,    0x000287, 0x00A7B1,    0x000288, 0x0001AE,    0x000289, 0x000244,
        0x00028A, 0x0001B1,    0x00028B, 0x0001B2,    0x00028C, 0x000245,    0x000292, 0x0001B7,
        0x00029D, 0x00A7B2,    0x00029E, 0x00A7B0,    0x000345, 0x000399,    0x000371, 0x000370,
        0x000373, 0x000372,    0x000377, 0x000376,    0x00037B, 0x0003FD,    0x00037C, 0x0003FE,
        0x00037D, 0x0003FF,    0x0003AC, 0x000386,    0x0003AD, 0x000388,    0x0003AE, 0x000389,
        0x0003AF, 0x00038A,    0x0003B1, 0x000391,    0x0003B2, 0x000392,    0x0003B3, 0x000393,
        0x0003B4, 0x000394,    0x0003B5, 0x000395,    0x0003B6, 0x000396,    0x0003B7, 0x000397,
        0x0003B8, 0x000398,    0x0003B9, 0x000399,    0x0003BA, 0x00039A,    0x0003BB, 0x00039B,
        0x0003BC, 0x00039C,    0x0003BD, 0x00039D,    0x0003BE, 0x00039E,    0x0003BF, 0x00039F,
        0x0003C0, 0x0003A0,    0x0003C1, 0x0003A1,    0x0003C2, 0x0003A3,    0x0003C3, 0x0003A3,
        0x0003C4, 0x0003A4,    0x0003C5, 0x0003A5,    0x0003C6, 0x0003A6,    0x0003C7, 0x0003A7,
        0x0003C8, 0x0003A8,    0x0003C9, 0x0003A9,    0x0003CA, 0x0003AA,    0x0003CB, 0x0003AB,
        0x0003CC, 0x00038C,    0x0003CD, 0x00038E,    0x0003CE, 0x00038F,    0x0003D0, 0x000392,
        0x0003D1, 0x000398,    0x0003D5, 0x0003A6,    0x0003D6, 0x0003A0,    0x0003D7, 0x0003CF,
        0x0003D9, 0x0003D8,    0x0003DB, 0x0003DA,    0x0003DD, 0x0003DC,    0x0003DF, 0x0003DE,
        0x0003E1, 0x0003E0,    0x0003E3, 0x0003E2,    0x0003E5, 0x0003E4,    0x0003E7, 0x0003E6,
        0x0003E9, 0x0003E8,    0x0003EB, 0x0003EA,    0x0003ED, 0x0003EC,    0x0003EF, 0x0003EE,
        0x0003F0, 0x00039A,    0x0003F1, 0x0003A1,    0x0003F2, 0x0003F9,    0x0003F3, 0x00037F,
        0x0003F5, 0x000395,    0x0003F8, 0x0003F7,    0x0003FB, 0x0003FA,    0x000430, 0x000410,
        0x000431, 0x000411,    0x000432, 0x000412,    0x000433, 0x000413,    0x000434, 0x000414,
        0x000435, 0x000415,    0x000436, 0x000416,    0x000437, 0x000417,    0x000438, 0x000418,
        0x000439, 0x000419,    0x00043A, 0x00041A,    0x00043B, 0x00041B,    0x00043C, 0x00041C,
        0x00043D, 0x00041D,    0x00043E, 0x00041E,    0x00043F, 0x00041F,    0x000440, 0x000420,
        0x000441, 0x000421,    0x000442, 0x000422,    0x000443, 0x000423,    0x000444, 0x000424,
        0x000445, 0x000425,    0x000446, 0x000426,    0x000447, 0x000427,    0x000448, 0x000428,
        0x000449, 0x000429,    0x00044A, 0x00042A,    0x00044B, 0x00042B,    0x00044C, 0x00042C,
        0x00044D, 0x00042D,    0x00044E, 0x00042E,    0x00044F, 0x00042F,    0x000450, 0x000400,
        0x000451, 0x000401,    0x000452, 0x000402,    0x000453, 0x000403,    0x000454, 0x000404,
        0x000455, 0x000405,    0x000456, 0x000406,    0x000457, 0x000407,    0x000458, 0x000408,
        0x000459, 0x000409,    0x00045A, 0x00040A,    0x00045B, 0x00040B,    0x00045C, 0x00040C,
        0x00045D, 0x00040D,    0x00045E, 0x00040E,    0x00045F, 0x00040F,    0x000461, 0x000460,
        0x000463, 0x000462,    0x000465, 0x000464,    0x000467, 0x000466,    0x000469, 0x000468,
        0x00046B, 0x00046A,    0x00046D, 0x00046C,    0x00046F, 0x00046E,    0x000471, 0x000470,
        0x000473, 0x000472,    0x000475, 0x000474,    0x000477, 0x000476,    0x000479, 0x000478,
        0x00047B, 0x00047A,    0x00047D, 0x00047C,    0x00047F, 0x00047E,    0x000481, 0x000480,
        0x00048B, 0x00048A,    0x00048D, 0x00048C,    0x00048F, 0x00048E,    0x000491, 0x000490,
        0x000493, 0x000492,    0x000495, 0x000494,    0x000497, 0x000496,    0x000499, 0x000498,
        0x00049B, 0x00049A,    0x00049D, 0x00049C,    0x00049F, 0x00049E,    0x0004A1, 0x0004A0,
        0x0004A3, 0x0004A2,    0x0004A5, 0x0004A4,    0x0004A7, 0x0004A6,    0x0004A9, 0x0004A8,
        0x0004AB, 0x0004AA,    0x0004AD, 0x0004AC,    0x0004AF, 0x0004AE,    0x0004B1, 0x0004B0,
        0x0004B3, 0x0004B2,    0x0004B5, 0x0004B4,    0x0004B7, 0x0004B6,    0x0004B9, 0x0004B8,
        0x0004BB, 0x0004BA,    0x0004BD, 0x0004BC,    0x0004BF, 0x0004BE,    0x0004C2, 0x0004C1,
        0x0004C4, 0x0004C3,    0x0004C6, 0x0004C5,    0x0004C8, 0x0004C7,    0x0004CA, 0x0004C9,
        0x0004CC, 0x0004CB,    0x0004CE, 0x0004CD,    0x0004CF, 0x0004C0,    0x0004D1, 0x0004D0,
        0x0004D3, 0x0004D2,    0x0004D5, 0x0004D4,    0x0004D7, 0x0004D6,    0x0004D9, 0x0004D8,
        0x0004DB, 0x0004DA,    0x0004DD, 0x0004DC,    0x0004DF, 0x0004DE,    0x0004E1, 0x0004E0,
        0x0004E3, 0x0004E2,    0x0004E5, 0x0004E4,    0x0004E7, 0x0004E6,    0x0004E9, 0x0004E8,
        0x0004EB, 0x0004EA,    0x0004ED, 0x0004EC,    0x0004EF, 0x0004EE,    0x0004F1, 0x0004F0,
        0x0004F3, 0x0004F2,    0x0004F5, 0x0004F4,    0x0004F7, 0x0004F6,    0x0004F9, 0x0004F8,
        0x0004FB, 0x0004FA,    0x0004FD, 0x0004FC,    0x0004FF, 0x0004FE,    0x000501, 0x000500,
        0x000503, 0x000502,    0x000505, 0x000504,    0x000507, 0x000506,    0x000509, 0x000508,
        0x00050B, 0x00050A,    0x00050D, 0x00050C,    0x00050F, 0x00050E,    0x000511, 0x000510,
        0x000513, 0x000512,    0x000515, 0x000514,    0x000517, 0x000516,    0x000519, 0x000518,
        0x00051B, 0x00051A,    0x00051D, 0x00051C,    0x00051F, 0x00051E,    0x000521, 0x000520,
        0x000523, 0x000522,    0x000525, 0x000524,    0x000527, 0x000526,    0x000529, 0x000528,
        0x00052B, 0x00052A,    0x00052D, 0x00052C,    0x00052F, 0x00052E,    0x000561, 0x000531,
        0x000562, 0x000532,    0x000563, 0x000533,    0x000564, 0x000534,    0x000565, 0x000535,
        0x000566, 0x000536,    0x000567, 0x000537,    0x000568, 0x000538,    0x000569, 0x000539,
        0x00056A, 0x00053A,    0x00056B, 0x00053B,    0x00056C, 0x00053C,    0x00056D, 0x00053D,
        0x00056E, 0x00053E,    0x00056F, 0x00053F,    0x000570, 0x000540,    0x000571, 0x000541,
        0x000572, 0x000542,    0x000573, 0x000543,    0x000574, 0x000544,    0x000575, 0x000545,
        0x000576, 0x000546,    0x000577, 0x000547,    0x000578, 0x000548,    0x000579, 0x000549,
        0x00057A, 0x00054A,    0x00057B, 0x00054B,    0x00057C, 0x00054C,    0x00057D, 0x00054D,
        0x00057E, 0x00054E,    0x00057F, 0x00054F,    0x000580, 0x000550,    0x000581, 0x000551,
        0x000582, 0x000552,    0x000583, 0x000553,    0x000584, 0x000554,    0x000585, 0x000555,
        0x000586, 0x000556,    0x0010D0, 0x001C90,    0x0010D1, 0x001C91,    0x0010D2, 0x001C92,
        0x0010D3, 0x001C93,    0x0010D4, 0x001C94,    0x0010D5, 0x001C95,    0x0010D6, 0x001C96,
        0x0010D7, 0x001C97,    0x0010D8, 0x001C98,    0x0010D9, 0x001C99,    0x0010DA, 0x001C9A,
        0x0010DB, 0x001C9B,    0x0010DC, 0x001C9C,    0x0010DD, 0x001C9D,    0x0010DE, 0x001C9E,
        0x0010DF, 0x001C9F,    0x0010E0, 0x001CA0,    0x0010E1, 0x001CA1,    0x0010E2, 0x001CA2,
        0x0010E3, 0x001CA3,    0x0010E4, 0x001CA4,    0x0010E5, 0x001CA5,    0x0010E6, 0x001CA6,
        0x0010E7, 0x001CA7,    0x0010E8, 0x001CA8,    0x0010E9, 0x001CA9,    0x0010EA, 0x001CAA,
        0x0010EB, 0x001CAB,    0x0010EC, 0x001CAC,    0x0010ED, 0x001CAD,    0x0010EE, 0x001CAE,
        0x0010EF, 0x001CAF,    0x0010F0, 0x001CB0,    0x0010F1, 0x001CB1,    0x0010F2, 0x001CB2,
        0x0010F3, 0x001CB3,    0x0010F4, 0x001CB4,    0x0010F5, 0x001CB5,    0x0010F6, 0x001CB6,
        0x0010F7, 0x001CB7,    0x0010F8, 0x001CB8,    0x0010F9, 0x001CB9,    0x0010FA, 0x001CBA,
        0x0010FD, 0x001CBD,    0x0010FE, 0x001CBE,    0x0010FF, 0x001CBF,    0x0013F8, 0x0013F0,
        0x0013F9, 0x0013F1,    0x0013FA, 0x0013F2,    0x0013FB, 0x0013F3,    0x0013FC, 0x0013F4,
        0x0013FD, 0x0013F5,    0x001C80, 0x000412,    0x001C81, 0x000414,    0x001C82, 0x00041E,
        0x001C83, 0x000421,    0x001C84, 0x000422,    0x001C85, 0x000422,    0x001C86, 0x00042A,
        0x001C87, 0x000462,    0x001C88, 0x00A64A,    0x001C8A, 0x001C89,    0x001D79, 0x00A77D,
        0x001D7D, 0x002C63,    0x001D8E, 0x00A7C6,    0x001E01, 0x001E00,    0x001E03, 0x001E02,
        0x001E05, 0x001E04,    0x001E07, 0x001E06,    0x001E09, 0x001E08,    0x001E0B, 0x001E0A,
        0x001E0D, 0x001E0C,    0x001E0F, 0x001E0E,    0x001E11, 0x001E10,    0x001E13, 0x001E12,
        0x001E15, 0x001E14,    0x001E17, 0x001E16,    0x001E19, 0x001E18,    0x001E1B, 0x001E1A,
        0x001E1D, 0x001E1C,    0x001E1F, 0x001E1E,    0x001E21, 0x001E20,    0x001E23, 0x001E22,
        0x001E25, 0x001E24,    0x001E27, 0x001E26,    0x001E29, 0x001E28,    0x001E2B, 0x001E2A,
        0x001E2D, 0x001E2C,    0x001E2F, 0x001E2E,    0x001E31, 0x001E30,    0x001E33, 0x001E32,
        0x001E35, 0x001E34,    0x001E37, 0x001E36,    0x001E39, 0x001E38,    0x001E3B, 0x001E3A,
        0x001E3D, 0x001E3C,    0x001E3F, 0x001E3E,    0x001E41, 0x001E40,    0x001E43, 0x001E42,
        0x001E45, 0x001E44,    0x001E47, 0x001E46,    0x001E49, 0x001E48,    0x001E4B, 0x001E4A,
        0x001E4D, 0x001E4C,    0x001E4F, 0x001E4E,    0x001E51, 0x001E50,    0x001E53, 0x001E52,
        0x001E55, 0x001E54,    0x001E57, 0x001E56,    0x001E59, 0x001E58,    0x001E5B, 0x001E5A,
        0x001E5D, 0x001E5C,    0x001E5F, 0x001E5E,    0x001E61, 0x001E60,    0x001E63, 0x001E62,
        0x001E65, 0x001E64,    0x001E67, 0x001E66,    0x001E69, 0x001E68,    0x001E6B, 0x001E6A,
        0x001E6D, 0x001E6C,    0x001E6F, 0x001E6E,    0x001E71, 0x001E70,    0x001E73, 0x001E72,
        0x001E75, 0x001E74,    0x001E77, 0x001E76,    0x001E79, 0x001E78,    0x001E7B, 0x001E7A,
        0x001E7D, 0x001E7C,    0x001E7F, 0x001E7E,    0x001E81, 0x001E80,    0x001E83, 0x001E82,
        0x001E85, 0x001E84,    0x001E87, 0x001E86,    0x001E89, 0x001E88,    0x001E8B, 0x001E8A,
        0x001E8D, 0x001E8C,    0x001E8F, 0x001E8E,    0x001E91, 0x001E90,    0x001E93, 0x001E92,
        0x001E95, 0x001E94,    0x001E9B, 0x001E60,    0x001EA1, 0x001EA0,    0x001EA3, 0x001EA2,
        0x001EA5, 0x001EA4,    0x001EA7, 0x001EA6,    0x001EA9, 0x001EA8,    0x001EAB, 0x001EAA,
        0x001EAD, 0x001EAC,    0x001EAF, 0x001EAE,    0x001EB1, 0x001EB0,    0x001EB3, 0x001EB2,
        0x001EB5, 0x001EB4,    0x001EB7, 0x001EB6,    0x001EB9, 0x001EB8,    0x001EBB, 0x001EBA,
        0x001EBD, 0x001EBC,    0x001EBF, 0x001EBE,    0x001EC1, 0x001EC0,    0x001EC3, 0x001EC2,
        0x001EC5, 0x001EC4,    0x001EC7, 0x001EC6,    0x001EC9, 0x001EC8,    0x001ECB, 0x001ECA,
        0x001ECD, 0x001ECC,    0x001ECF, 0x001ECE,    0x001ED1, 0x001ED0,    0x001ED3, 0x001ED2,
        0x001ED5, 0x001ED4,    0x001ED7, 0x001ED6,    0x001ED9, 0x001ED8,    0x001EDB, 0x001EDA,
        0x001EDD, 0x001EDC,    0x001EDF, 0x001EDE,    0x001EE1, 0x001EE0,    0x001EE3, 0x001EE2,
        0x001EE5, 0x001EE4,    0x001EE7, 0x001EE6,    0x001EE9, 0x001EE8,    0x001EEB, 0x001EEA,
        0x001EED, 0x001EEC,    0x001EEF, 0x001EEE,    0x001EF1, 0x001EF0,    0x001EF3, 0x001EF2,
        0x001EF5, 0x001EF4,    0x001EF7, 0x001EF6,    0x001EF9, 0x001EF8,    0x001EFB, 0x001EFA,
        0x001EFD, 0x001EFC,    0x001EFF, 0x001EFE,    0x001F00, 0x001F08,    0x001F01, 0x001F09,
        0x001F02, 0x001F0A,    0x001F03, 0x001F0B,    0x001F04, 0x001F0C,    0x001F05, 0x001F0D,
        0x001F06, 0x001F0E,    0x001F07, 0x001F0F,    0x001F10, 0x001F18,    0x001F11, 0x001F19,
        0x001F12, 0x001F1A,    0x001F13, 0x001F1B,    0x001F14, 0x001F1C,    0x001F15, 0x001F1D,
        0x001F20, 0x001F28,    0x001F21, 0x001F29,    0x001F22, 0x001F2A,    0x001F23, 0x001F2B,
        0x001F24, 0x001F2C,    0x001F25, 0x001F2D,    0x001F26, 0x001F2E,    0x001F27, 0x001F2F,
        0x001F30, 0x001F38,    0x001F31, 0x001F39,    0x001F32, 0x001F3A,    0x001F33, 0x001F3B,
        0x001F34, 0x001F3C,    0x001F35, 0x001F3D,    0x001F36, 0x001F3E,    0x001F37, 0x001F3F,
        0x001F40, 0x001F48,    0x001F41, 0x001F49,    0x001F42, 0x001F4A,    0x001F43, 0x001F4B,
        0x001F44, 0x001F4C,    0x001F45, 0x001F4D,    0x001F51, 0x001F59,    0x001F53, 0x001F5B,
        0x001F55, 0x001F5D,    0x001F57, 0x001F5F,    0x001F60, 0x001F68,    0x001F61, 0x001F69,
        0x001F62, 0x001F6A,    0x001F63, 0x001F6B,    0x001F64, 0x001F6C,    0x001F65, 0x001F6D,
        0x001F66, 0x001F6E,    0x001F67, 0x001F6F,    0x001F70, 0x001FBA,    0x001F71, 0x001FBB,
        0x001F72, 0x001FC8,    0x001F73, 0x001FC9,    0x001F74, 0x001FCA,    0x001F75, 0x001FCB,
        0x001F76, 0x001FDA,    0x001F77, 0x001FDB,    0x001F78, 0x001FF8,    0x001F79, 0x001FF9,
        0x001F7A, 0x001FEA,    0x001F7B, 0x001FEB,    0x001F7C, 0x001FFA,    0x001F7D, 0x001FFB,
        0x001F80, 0x001F88,    0x001F81, 0x001F89,    0x001F82, 0x001F8A,    0x001F83, 0x001F8B,
        0x001F84, 0x001F8C,    0x001F85, 0x001F8D,    0x001F86, 0x001F8E,    0x001F87, 0x001F8F,
        0x001F90, 0x001F98,    0x001F91, 0x001F99,    0x001F92, 0x001F9A,    0x001F93, 0x001F9B,
        0x001F94, 0x001F9C,    0x001F95, 0x001F9D,    0x001F96, 0x001F9E,    0x001F97, 0x001F9F,
        0x001FA0, 0x001FA8,    0x001FA1, 0x001FA9,    0x001FA2, 0x001FAA,    0x001FA3, 0x001FAB,
        0x001FA4, 0x001FAC,    0x001FA5, 0x001FAD,    0x001FA6, 0x001FAE,    0x001FA7, 0x001FAF,
        0x001FB0, 0x001FB8,    0x001FB1, 0x001FB9,    0x001FB3, 0x001FBC,    0x001FBE, 0x000399,
        0x001FC3, 0x001FCC,    0x001FD0, 0x001FD8,    0x001FD1, 0x001FD9,    0x001FE0, 0x001FE8,
        0x001FE1, 0x001FE9,    0x001FE5, 0x001FEC,    0x001FF3, 0x001FFC,    0x00214E, 0x002132,
        0x002170, 0x002160,    0x002171, 0x002161,    0x002172, 0x002162,    0x002173, 0x002163,
        0x002174, 0x002164,    0x002175, 0x002165,    0x002176, 0x002166,    0x002177, 0x002167,
        0x002178, 0x002168,    0x002179, 0x002169,    0x00217A, 0x00216A,    0x00217B, 0x00216B,
        0x00217C, 0x00216C,    0x00217D, 0x00216D,    0x00217E, 0x00216E,    0x00217F, 0x00216F,
        0x002184, 0x002183,    0x0024D0, 0x0024B6,    0x0024D1, 0x0024B7,    0x0024D2, 0x0024B8,
        0x0024D3, 0x0024B9,    0x0024D4, 0x0024BA,    0x0024D5, 0x0024BB,    0x0024D6, 0x0024BC,
        0x0024D7, 0x0024BD,    0x0024D8, 0x0024BE,    0x0024D9, 0x0024BF,    0x0024DA, 0x0024C0,
        0x0024DB, 0x0024C1,    0x0024DC, 0x0024C2,    0x0024DD, 0x0024C3,    0x0024DE, 0x0024C4,
        0x0024DF, 0x0024C5,    0x0024E0, 0x0024C6,    0x0024E1, 0x0024C7,    0x0024E2, 0x0024C8,
        0x0024E3, 0x0024C9,    0x0024E4, 0x0024CA,    0x0024E5, 0x0024CB,    0x0024E6, 0x0024CC,
        0x0024E7, 0x0024CD,    0x0024E8, 0x0024CE,    0x0024E9, 0x0024CF,    0x002C30, 0x002C00,
        0x002C31, 0x002C01,    0x002C32, 0x002C02,    0x002C33, 0x002C03,    0x002C34, 0x002C04,
        0x002C35, 0x002C05,    0x002C36, 0x002C06,    0x002C37, 0x002C07,    0x002C38, 0x002C08,
        0x002C39, 0x002C09,    0x002C3A, 0x002C0A,    0x002C3B, 0x002C0B,    0x002C3C, 0x002C0C,
        0x002C3D, 0x002C0D,    0x002C3E, 0x002C0E,    0x002C3F, 0x002C0F,    0x002C40, 0x002C10,
        0x002C41, 0x002C11,    0x002C42, 0x002C12,    0x002C43, 0x002C13,    0x002C44, 0x002C14,
        0x002C45, 0x002C15,    0x002C46, 0x002C16,    0x002C47, 0x002C17,    0x002C48, 0x002C18,
        0x002C49, 0x002C19,    0x002C4A, 0x002C1A,    0x002C4B, 0x002C1B,    0x002C4C, 0x002C1C,
        0x002C4D, 0x002C1D,    0x002C4E, 0x002C1E,    0x002C4F, 0x002C1F,    0x002C50, 0x002C20,
        0x002C51, 0x002C21,    0x002C52, 0x002C22,    0x002C53, 0x002C23,    0x002C54, 0x002C24,
        0x002C55, 0x002C25,    0x002C56, 0x002C26,    0x002C57, 0x002C27,    0x002C58, 0x002C28,
        0x002C59, 0x002C29,    0x002C5A, 0x002C2A,    0x002C5B, 0x002C2B,    0x002C5C, 0x002C2C,
        0x002C5D, 0x002C2D,    0x002C5E, 0x002C2E,    0x002C5F, 0x002C2F,    0x002C61, 0x002C60,
        0x002C65, 0x00023A,    0x002C66, 0x00023E,    0x002C68, 0x002C67,    0x002C6A, 0x002C69,
        0x002C6C, 0x002C6B,    0x002C73, 0x002C72,    0x002C76, 0x002C75,    0x002C81, 0x002C80,
        0x002C83, 0x002C82,    0x002C85, 0x002C84,    0x002C87, 0x002C86,    0x002C89, 0x002C88,
        0x002C8B, 0x002C8A,    0x002C8D, 0x002C8C,    0x002C8F, 0x002C8E,    0x002C91, 0x002C90,
        0x002C93, 0x002C92,    0x002C95, 0x002C94,    0x002C97, 0x002C96,    0x002C99, 0x002C98,
        0x002C9B, 0x002C9A,    0x002C9D, 0x002C9C,    0x002C9F, 0x002C9E,    0x002CA1, 0x002CA0,
        0x002CA3, 0x002CA2,    0x002CA5, 0x002CA4,    0x002CA7, 0x002CA6,    0x002CA9, 0x002CA8,
        0x002CAB, 0x002CAA,    0x002CAD, 0x002CAC,    0x002CAF, 0x002CAE,    0x002CB1, 0x002CB0,
        0x002CB3, 0x002CB2,    0x002CB5, 0x002CB4,    0x002CB7, 0x002CB6,    0x002CB9, 0x002CB8,
        0x002CBB, 0x002CBA,    0x002CBD, 0x002CBC,    0x002CBF, 0x002CBE,    0x002CC1, 0x002CC0,
        0x002CC3, 0x002CC2,    0x002CC5, 0x002CC4,    0x002CC7, 0x002CC6,    0x002CC9, 0x002CC8,
        0x002CCB, 0x002CCA,    0x002CCD, 0x002CCC,    0x002CCF, 0x002CCE,    0x002CD1, 0x002CD0,
        0x002CD3, 0x002CD2,    0x002CD5, 0x002CD4,    0x002CD7, 0x002CD6,    0x002CD9, 0x002CD8,
        0x002CDB, 0x002CDA,    0x002CDD, 0x002CDC,    0x002CDF, 0x002CDE,    0x002CE1, 0x002CE0,
        0x002CE3, 0x002CE2,    0x002CEC, 0x002CEB,    0x002CEE, 0x002CED,    0x002CF3, 0x002CF2,
        0x002D00, 0x0010A0,    0x002D01, 0x0010A1,    0x002D02, 0x0010A2,    0x002D03, 0x0010A3,
        0x002D04, 0x0010A4,    0x002D05, 0x0010A5,    0x002D06, 0x0010A6,    0x002D07, 0x0010A7,
        0x002D08, 0x0010A8,    0x002D09, 0x0010A9,    0x002D0A, 0x0010AA,    0x002D0B, 0x0010AB,
        0x002D0C, 0x0010AC,    0x002D0D, 0x0010AD,    0x002D0E, 0x0010AE,    0x002D0F, 0x0010AF,
        0x002D10, 0x0010B0,    0x002D11, 0x0010B1,    0x002D12, 0x0010B2,    0x002D13, 0x0010B3,
        0x002D14, 0x0010B4,    0x002D15, 0x0010B5,    0x002D16, 0x0010B6,    0x002D17, 0x0010B7,
        0x002D18, 0x0010B8,    0x002D19, 0x0010B9,    0x002D1A, 0x0010BA,    0x002D1B, 0x0010BB,
        0x002D1C, 0x0010BC,    0x002D1D, 0x0010BD,    0x002D1E, 0x0010BE,    0x002D1F, 0x0010BF,
        0x002D20, 0x0010C0,    0x002D21, 0x0010C1,    0x002D22, 0x0010C2,    0x002D23, 0x0010C3,
        0x002D24, 0x0010C4,    0x002D25, 0x0010C5,    0x002D27, 0x0010C7,    0x002D2D, 0x0010CD,
        0x00A641, 0x00A640,    0x00A643, 0x00A642,    0x00A645, 0x00A644,    0x00A647, 0x00A646,
        0x00A649, 0x00A648,    0x00A64B, 0x00A64A,    0x00A64D, 0x00A64C,    0x00A64F, 0x00A64E,
        0x00A651, 0x00A650,    0x00A653, 0x00A652,    0x00A655, 0x00A654,    0x00A657, 0x00A656,
        0x00A659, 0x00A658,    0x00A65B, 0x00A65A,    0x00A65D, 0x00A65C,    0x00A65F, 0x00A65E,
        0x00A661, 0x00A660,    0x00A663, 0x00A662,    0x00A665, 0x00A664,    0x00A667, 0x00A666,
        0x00A669, 0x00A668,    0x00A66B, 0x00A66A,    0x00A66D, 0x00A66C,    0x00A681, 0x00A680,
        0x00A683, 0x00A682,    0x00A685, 0x00A684,    0x00A687, 0x00A686,    0x00A689, 0x00A688,
        0x00A68B, 0x00A68A,    0x00A68D, 0x00A68C,    0x00A68F, 0x00A68E,    0x00A691, 0x00A690,
        0x00A693, 0x00A692,    0x00A695, 0x00A694,    0x00A697, 0x00A696,    0x00A699, 0x00A698,
        0x00A69B, 0x00A69A,    0x00A723, 0x00A722,    0x00A725, 0x00A724,    0x00A727, 0x00A726,
        0x00A729, 0x00A728,    0x00A72B, 0x00A72A,    0x00A72D, 0x00A72C,    0x00A72F, 0x00A72E,
        0x00A733, 0x00A732,    0x00A735, 0x00A734,    0x00A737, 0x00A736,    0x00A739, 0x00A738,
        0x00A73B, 0x00A73A,    0x00A73D, 0x00A73C,    0x00A73F, 0x00A73E,    0x00A741, 0x00A740,
        0x00A743, 0x00A742,    0x00A745, 0x00A744,    0x00A747, 0x00A746,    0x00A749, 0x00A748,
        0x00A74B, 0x00A74A,    0x00A74D, 0x00A74C,    0x00A74F, 0x00A74E,    0x00A751, 0x00A750,
        0x00A753, 0x00A752,    0x00A755, 0x00A754,    0x00A757, 0x00A756,    0x00A759, 0x00A758,
        0x00A75B, 0x00A75A,    0x00A75D, 0x00A75C,    0x00A75F, 0x00A75E,    0x00A761, 0x00A760,
        0x00A763, 0x00A762,    0x00A765, 0x00A764,    0x00A767, 0x00A766,    0x00A769, 0x00A768,
        0x00A76B, 0x00A76A,    0x00A76D, 0x00A76C,    0x00A76F, 0x00A76E,    0x00A77A, 0x00A779,
        0x00A77C, 0x00A77B,    0x00A77F, 0x00A77E,    0x00A781, 0x00A780,    0x00A783, 0x00A782,
        0x00A785, 0x00A784,    0x00A787, 0x00A786,    0x00A78C, 0x00A78B,    0x00A791, 0x00A790,
        0x00A793, 0x00A792,    0x00A794, 0x00A7C4,    0x00A797, 0x00A796,    0x00A799, 0x00A798,
        0x00A79B, 0x00A79A,    0x00A79D, 0x00A79C,    0x00A79F, 0x00A79E,    0x00A7A1, 0x00A7A0,
        0x00A7A3, 0x00A7A2,    0x00A7A5, 0x00A7A4,    0x00A7A7, 0x00A7A6,    0x00A7A9, 0x00A7A8,
        0x00A7B5, 0x00A7B4,    0x00A7B7, 0x00A7B6,    0x00A7B9, 0x00A7B8,    0x00A7BB, 0x00A7BA,
        0x00A7BD, 0x00A7BC,    0x00A7BF, 0x00A7BE,    0x00A7C1, 0x00A7C0,    0x00A7C3, 0x00A7C2,
        0x00A7C8, 0x00A7C7,    0x00A7CA, 0x00A7C9,    0x00A7CD, 0x00A7CC,    0x00A7D1, 0x00A7D0,
        0x00A7D7, 0x00A7D6,    0x00A7D9, 0x00A7D8,    0x00A7DB, 0x00A7DA,    0x00A7F6, 0x00A7F5,
        0x00AB53, 0x00A7B3,    0x00AB70, 0x0013A0,    0x00AB71, 0x0013A1,    0x00AB72, 0x0013A2,
        0x00AB73, 0x0013A3,    0x00AB74, 0x0013A4,    0x00AB75, 0x0013A5,    0x00AB76, 0x0013A6,
        0x00AB77, 0x0013A7,    0x00AB78, 0x0013A8,    0x00AB79, 0x0013A9,    0x00AB7A, 0x0013AA,
        0x00AB7B, 0x0013AB,    0x00AB7C, 0x0013AC,    0x00AB7D, 0x0013AD,    0x00AB7E, 0x0013AE,
        0x00AB7F, 0x0013AF,    0x00AB80, 0x0013B0,    0x00AB81, 0x0013B1,    0x00AB82, 0x0013B2,
        0x00AB83, 0x0013B3,    0x00AB84, 0x0013B4,    0x00AB85, 0x0013B5,    0x00AB86, 0x0013B6,
        0x00AB87, 0x0013B7,    0x00AB88, 0x0013B8,    0x00AB89, 0x0013B9,    0x00AB8A, 0x0013BA,
        0x00AB8B, 0x0013BB,    0x00AB8C, 0x0013BC,    0x00AB8D, 0x0013BD,    0x00AB8E, 0x0013BE,
        0x00AB8F, 0x0013BF,    0x00AB90, 0x0013C0,    0x00AB91, 0x0013C1,    0x00AB92, 0x0013C2,
        0x00AB93, 0x0013C3,    0x00AB94, 0x0013C4,    0x00AB95, 0x0013C5,    0x00AB96, 0x0013C6,
        0x00AB97, 0x0013C7,    0x00AB98, 0x0013C8,    0x00AB99, 0x0013C9,    0x00AB9A, 0x0013CA,
        0x00AB9B, 0x0013CB,    0x00AB9C, 0x0013CC,    0x00AB9D, 0x0013CD,    0x00AB9E, 0x0013CE,
        0x00AB9F, 0x0013CF,    0x00ABA0, 0x0013D0,    0x00ABA1, 0x0013D1,    0x00ABA2, 0x0013D2,
        0x00ABA3, 0x0013D3,    0x00ABA4, 0x0013D4,    0x00ABA5, 0x0013D5,    0x00ABA6, 0x0013D6,
        0x00ABA7, 0x0013D7,    0x00ABA8, 0x0013D8,    0x00ABA9, 0x0013D9,    0x00ABAA, 0x0013DA,
        0x00ABAB, 0x0013DB,    0x00ABAC, 0x0013DC,    0x00ABAD, 0x0013DD,    0x00ABAE, 0x0013DE,
        0x00ABAF, 0x0013DF,    0x00ABB0, 0x0013E0,    0x00ABB1, 0x0013E1,    0x00ABB2, 0x0013E2,
        0x00ABB3, 0x0013E3,    0x00ABB4, 0x0013E4,    0x00ABB5, 0x0013E5,    0x00ABB6, 0x0013E6,
        0x00ABB7, 0x0013E7,    0x00ABB8, 0x0013E8,    0x00ABB9, 0x0013E9,    0x00ABBA, 0x0013EA,
        0x00ABBB, 0x0013EB,    0x00ABBC, 0x0013EC,    0x00ABBD, 0x0013ED,    0x00ABBE, 0x0013EE,
        0x00ABBF, 0x0013EF,    0x00FF41, 0x00FF21,    0x00FF42, 0x00FF22,    0x00FF43, 0x00FF23,
        0x00FF44, 0x00FF24,    0x00FF45, 0x00FF25,    0x00FF46, 0x00FF26,    0x00FF47, 0x00FF27,
        0x00FF48, 0x00FF28,    0x00FF49, 0x00FF29,    0x00FF4A, 0x00FF2A,    0x00FF4B, 0x00FF2B,
        0x00FF4C, 0x00FF2C,    0x00FF4D, 0x00FF2D,    0x00FF4E, 0x00FF2E,    0x00FF4F, 0x00FF2F,
        0x00FF50, 0x00FF30,    0x00FF51, 0x00FF31,    0x00FF52, 0x00FF32,    0x00FF53, 0x00FF33,
        0x00FF54, 0x00FF34,    0x00FF55, 0x00FF35,    0x00FF56, 0x00FF36,    0x00FF57, 0x00FF37,
        0x00FF58, 0x00FF38,    0x00FF59, 0x00FF39,    0x00FF5A, 0x00FF3A,    0x010428, 0x010400,
        0x010429, 0x010401,    0x01042A, 0x010402,    0x01042B, 0x010403,    0x01042C, 0x010404,
        0x01042D, 0x010405,    0x01042E, 0x010406,    0x01042F, 0x010407,    0x010430, 0x010408,
        0x010431, 0x010409,    0x010432, 0x01040A,    0x010433, 0x01040B,    0x010434, 0x01040C,
        0x010435, 0x01040D,    0x010436, 0x01040E,    0x010437, 0x01040F,    0x010438, 0x010410,
        0x010439, 0x010411,    0x01043A, 0x010412,    0x01043B, 0x010413,    0x01043C, 0x010414,
        0x01043D, 0x010415,    0x01043E, 0x010416,    0x01043F, 0x010417,    0x010440, 0x010418,
        0x010441, 0x010419,    0x010442, 0x01041A,    0x010443, 0x01041B,    0x010444, 0x01041C,
        0x010445, 0x01041D,    0x010446, 0x01041E,    0x010447, 0x01041F,    0x010448, 0x010420,
        0x010449, 0x010421,    0x01044A, 0x010422,    0x01044B, 0x010423,    0x01044C, 0x010424,
        0x01044D, 0x010425,    0x01044E, 0x010426,    0x01044F, 0x010427,    0x0104D8, 0x0104B0,
        0x0104D9, 0x0104B1,    0x0104DA, 0x0104B2,    0x0104DB, 0x0104B3,    0x0104DC, 0x0104B4,
        0x0104DD, 0x0104B5,    0x0104DE, 0x0104B6,    0x0104DF, 0x0104B7,    0x0104E0, 0x0104B8,
        0x0104E1, 0x0104B9,    0x0104E2, 0x0104BA,    0x0104E3, 0x0104BB,    0x0104E4, 0x0104BC,
        0x0104E5, 0x0104BD,    0x0104E6, 0x0104BE,    0x0104E7, 0x0104BF,    0x0104E8, 0x0104C0,
        0x0104E9, 0x0104C1,    0x0104EA, 0x0104C2,    0x0104EB, 0x0104C3,    0x0104EC, 0x0104C4,
        0x0104ED, 0x0104C5,    0x0104EE, 0x0104C6,    0x0104EF, 0x0104C7,    0x0104F0, 0x0104C8,
        0x0104F1, 0x0104C9,    0x0104F2, 0x0104CA,    0x0104F3, 0x0104CB,    0x0104F4, 0x0104CC,
        0x0104F5, 0x0104CD,    0x0104F6, 0x0104CE,    0x0104F7, 0x0104CF,    0x0104F8, 0x0104D0,
        0x0104F9, 0x0104D1,    0x0104FA, 0x0104D2,    0x0104FB, 0x0104D3,    0x010597, 0x010570,
        0x010598, 0x010571,    0x010599, 0x010572,    0x01059A, 0x010573,    0x01059B, 0x010574,
        0x01059C, 0x010575,    0x01059D, 0x010576,    0x01059E, 0x010577,    0x01059F, 0x010578,
        0x0105A0, 0x010579,    0x0105A1, 0x01057A,    0x0105A3, 0x01057C,    0x0105A4, 0x01057D,
        0x0105A5, 0x01057E,    0x0105A6, 0x01057F,    0x0105A7, 0x010580,    0x0105A8, 0x010581,
        0x0105A9, 0x010582,    0x0105AA, 0x010583,    0x0105AB, 0x010584,    0x0105AC, 0x010585,
        0x0105AD, 0x010586,    0x0105AE, 0x010587,    0x0105AF, 0x010588,    0x0105B0, 0x010589,
        0x0105B1, 0x01058A,    0x0105B3, 0x01058C,    0x0105B4, 0x01058D,    0x0105B5, 0x01058E,
        0x0105B6, 0x01058F,    0x0105B7, 0x010590,    0x0105B8, 0x010591,    0x0105B9, 0x010592,
        0x0105BB, 0x010594,    0x0105BC, 0x010595,    0x010CC0, 0x010C80,    0x010CC1, 0x010C81,
        0x010CC2, 0x010C82,    0x010CC3, 0x010C83,    0x010CC4, 0x010C84,    0x010CC5, 0x010C85,
        0x010CC6, 0x010C86,    0x010CC7, 0x010C87,    0x010CC8, 0x010C88,    0x010CC9, 0x010C89,
        0x010CCA, 0x010C8A,    0x010CCB, 0x010C8B,    0x010CCC, 0x010C8C,    0x010CCD, 0x010C8D,
        0x010CCE, 0x010C8E,    0x010CCF, 0x010C8F,    0x010CD0, 0x010C90,    0x010CD1, 0x010C91,
        0x010CD2, 0x010C92,    0x010CD3, 0x010C93,    0x010CD4, 0x010C94,    0x010CD5, 0x010C95,
        0x010CD6, 0x010C96,    0x010CD7, 0x010C97,    0x010CD8, 0x010C98,    0x010CD9, 0x010C99,
        0x010CDA, 0x010C9A,    0x010CDB, 0x010C9B,    0x010CDC, 0x010C9C,    0x010CDD, 0x010C9D,
        0x010CDE, 0x010C9E,    0x010CDF, 0x010C9F,    0x010CE0, 0x010CA0,    0x010CE1, 0x010CA1,
        0x010CE2, 0x010CA2,    0x010CE3, 0x010CA3,    0x010CE4, 0x010CA4,    0x010CE5, 0x010CA5,
        0x010CE6, 0x010CA6,    0x010CE7, 0x010CA7,    0x010CE8, 0x010CA8,    0x010CE9, 0x010CA9,
        0x010CEA, 0x010CAA,    0x010CEB, 0x010CAB,    0x010CEC, 0x010CAC,    0x010CED, 0x010CAD,
        0x010CEE, 0x010CAE,    0x010CEF, 0x010CAF,    0x010CF0, 0x010CB0,    0x010CF1, 0x010CB1,
        0x010CF2, 0x010CB2,    0x010D70, 0x010D50,    0x010D71, 0x010D51,    0x010D72, 0x010D52,
        0x010D73, 0x010D53,    0x010D74, 0x010D54,    0x010D75, 0x010D55,    0x010D76, 0x010D56,
        0x010D77, 0x010D57,    0x010D78, 0x010D58,    0x010D79, 0x010D59,    0x010D7A, 0x010D5A,
        0x010D7B, 0x010D5B,    0x010D7C, 0x010D5C,    0x010D7D, 0x010D5D,    0x010D7E, 0x010D5E,
        0x010D7F, 0x010D5F,    0x010D80, 0x010D60,    0x010D81, 0x010D61,    0x010D82, 0x010D62,
        0x010D83, 0x010D63,    0x010D84, 0x010D64,    0x010D85, 0x010D65,    0x0118C0, 0x0118A0,
        0x0118C1, 0x0118A1,    0x0118C2, 0x0118A2,    0x0118C3, 0x0118A3,    0x0118C4, 0x0118A4,
        0x0118C5, 0x0118A5,    0x0118C6, 0x0118A6,    0x0118C7, 0x0118A7,    0x0118C8, 0x0118A8,
        0x0118C9, 0x0118A9,    0x0118CA, 0x0118AA,    0x0118CB, 0x0118AB,    0x0118CC, 0x0118AC,
        0x0118CD, 0x0118AD,    0x0118CE, 0x0118AE,    0x0118CF, 0x0118AF,    0x0118D0, 0x0118B0,
        0x0118D1, 0x0118B1,    0x0118D2, 0x0118B2,    0x0118D3, 0x0118B3,    0x0118D4, 0x0118B4,
        0x0118D5, 0x0118B5,    0x0118D6, 0x0118B6,    0x0118D7, 0x0118B7,    0x0118D8, 0x0118B8,
        0x0118D9, 0x0118B9,    0x0118DA, 0x0118BA,    0x0118DB, 0x0118BB,    0x0118DC, 0x0118BC,
        0x0118DD, 0x0118BD,    0x0118DE, 0x0118BE,    0x0118DF, 0x0118BF,    0x016E60, 0x016E40,
        0x016E61, 0x016E41,    0x016E62, 0x016E42,    0x016E63, 0x016E43,    0x016E64, 0x016E44,
        0x016E65, 0x016E45,    0x016E66, 0x016E46,    0x016E67, 0x016E47,    0x016E68, 0x016E48,
        0x016E69, 0x016E49,    0x016E6A, 0x016E4A,    0x016E6B, 0x016E4B,    0x016E6C, 0x016E4C,
        0x016E6D, 0x016E4D,    0x016E6E, 0x016E4E,    0x016E6F, 0x016E4F,    0x016E70, 0x016E50,
        0x016E71, 0x016E51,    0x016E72, 0x016E52,    0x016E73, 0x016E53,    0x016E74, 0x016E54,
        0x016E75, 0x016E55,    0x016E76, 0x016E56,    0x016E77, 0x016E57,    0x016E78, 0x016E58,
        0x016E79, 0x016E59,    0x016E7A, 0x016E5A,    0x016E7B, 0x016E5B,    0x016E7C, 0x016E5C,
        0x016E7D, 0x016E5D,    0x016E7E, 0x016E5E,    0x016E7F, 0x016E5F,    0x01E922, 0x01E900,
        0x01E923, 0x01E901,    0x01E924, 0x01E902,    0x01E925, 0x01E903,    0x01E926, 0x01E904,
        0x01E927, 0x01E905,    0x01E928, 0x01E906,    0x01E929, 0x01E907,    0x01E92A, 0x01E908,
        0x01E92B, 0x01E909,    0x01E92C, 0x01E90A,    0x01E92D, 0x01E90B,    0x01E92E, 0x01E90C,
        0x01E92F, 0x01E90D,    0x01E930, 0x01E90E,    0x01E931, 0x01E90F,    0x01E932, 0x01E910,
        0x01E933, 0x01E911,    0x01E934, 0x01E912,    0x01E935, 0x01E913,    0x01E936, 0x01E914,
        0x01E937, 0x01E915,    0x01E938, 0x01E916,    0x01E939, 0x01E917,    0x01E93A, 0x01E918,
        0x01E93B, 0x01E919,    0x01E93C, 0x01E91A,    0x01E93D, 0x01E91B,    0x01E93E, 0x01E91C,
        0x01E93F, 0x01E91D,    0x01E940, 0x01E91E,    0x01E941, 0x01E91F,    0x01E942, 0x01E920,
        0x01E943, 0x01E921,
    };

    // use binary search to try to find c32 in the lower side of the lower/upper pairs in the table

    size_t left = 0;
    size_t right = std::size(lower_upper) / 2;

    while (left < right) {
        // look for c32 in the half-open range of indices [left, right)
        const size_t mid = left + (right - left) / 2;
        const uint32_t lower = lower_upper[mid * 2];

        if (c32 < lower)
            right = mid;
        else if (c32 > lower)
            left = mid + 1;
        else
            return lower_upper[mid * 2 + 1]; // c32 found: return the associated upper
    }

    return c32; // c32 is not in the lower_upper table; return it unchanged
}


// return given string uppercased and with certain punctuation filtered
std::string eliza_uppercase(const std::string & utf8_string)
{
    /*  Make reasonable efforts to convert the user's text into
        ELIZA-compatible characters. ELIZA was written expecting only
        characters in the BCD character set, so these issues didn't
        arise. This reinterpretation is a matter of taste.

        People may type fancy quotation marks and apostrophes, or copy
        and paste into ELIZA text from documents containing such characters.
        Punctuation, apart from comma and full stop, may get attached to
        words so that they are not recognised: e.g. COMPUTER! is not a
        keyword. We'll remove or reinterpret such punctuation.

        E.g. from https://www.wired.com/story/ai-mother-eliza-claude-therapy/
        dated 27 October 2025, where CLAUDE SONNET 4 is talking to an
        implementation of ELIZA/DOCTOR and says
            "I'm not entirely certain---maybe the nervousness was there before,
             but I only became aware of it when I sat down in this chair."
        Perhaps an '---' (EM DASH) is best interpreted as a comma, otherwise
        someone pasting that sentence into ELIZA/DOCTOR will get the response
            "IS IT BECAUSE YOU ARE NOT ENTIRELY CERTAIN---MAYBE THE NERVOUSNESS
             WAS THERE BEFORE THAT YOU CAME TO ME"
        instead of
            "IS IT BECAUSE YOU ARE NOT ENTIRELY CERTAIN THAT YOU CAME TO ME"
        which seems a little better. */

    std::string result;
    std::u32string utf32(utf8_to_utf32(utf8_string));
    for (auto ch : utf32) {
        const uint32_t c32 = static_cast<uint32_t>(ch);
        switch (c32) {
        case 0x2019:        // 'RIGHT SINGLE QUOTATION MARK' (U+2019)
            result += '\''; //   => 'APOSTROPHE' (U+0027)
            break;          // [hoping I’m will become I'M, for example]

        case 0x2018:        // 'LEFT SINGLE QUOTATION MARK' (U+2018)
        case 0x0060:        // 'GRAVE ACCENT' (U+0060) [backtick]
        case 0x0022:        // 'QUOTATION MARK' (U+0022)
        case 0x00AB:        // 'LEFT-POINTING DOUBLE ANGLE QUOTATION MARK' (U+00AB)
        case 0x00BB:        // 'RIGHT-POINTING DOUBLE ANGLE QUOTATION MARK' (U+00BB)
        case 0x201A:        // 'SINGLE LOW-9 QUOTATION MARK' (U+201A)
        case 0x201B:        // 'SINGLE HIGH-REVERSED-9 QUOTATION MARK' (U+201B)
        case 0x201C:        // 'LEFT DOUBLE QUOTATION MARK' (U+201C)
        case 0x201D:        // 'RIGHT DOUBLE QUOTATION MARK' (U+201D)
        case 0x201E:        // 'DOUBLE LOW-9 QUOTATION MARK' (U+201E)
        case 0x201F:        // 'DOUBLE HIGH-REVERSED-9 QUOTATION MARK' (U+201F)
        case 0x2039:        // 'SINGLE LEFT-POINTING ANGLE QUOTATION MARK' (U+2039)
        case 0x203A:        // 'SINGLE RIGHT-POINTING ANGLE QUOTATION MARK' (U+203A)
            result += ' ';  //   => 'SPACE' (U+0020)
            break;

        case 0x0021:        // 'EXCLAMATION MARK' (U+0021)
        case 0x003F:        // 'QUESTION MARK' (U+003F)
            result += '.';  //   => 'FULL STOP' (U+002E)
            break;

        case 0x00A1:        // 'INVERTED EXCLAMATION MARK' (U+00A1)
        case 0x00BF:        // 'INVERTED QUESTION MARK' (U+00BF)
            result += ' ';  //   => 'SPACE' (U+0020)
            break;

        case 0x003A:        // 'COLON' (U+003A)
        case 0x003B:        // 'SEMICOLON' (U+003B)
        case 0x2013:        // 'EN DASH' (U+2013)
        case 0x2014:        // 'EM DASH' (U+2014)
            result += ',';  //   => 'COMMA' (U+002C)
            break;

        case 0x00DF:        // 'LATIN SMALL LETTER SHARP S' (U+00DF)
            result += "SS";
            break;
        case 0xFB00:        // 'LATIN SMALL LIGATURE FF' (U+FB00)
            result += "FF";
            break;
        case 0xFB01:        // 'LATIN SMALL LIGATURE FI' (U+FB01)
            result += "FI";
            break;
        case 0xFB02:        // 'LATIN SMALL LIGATURE FL' (U+FB02)
            result += "FL";
            break;
        case 0xFB03:        // 'LATIN SMALL LIGATURE FFI' (U+FB03)
            result += "FFI";
            break;
        case 0xFB04:        // 'LATIN SMALL LIGATURE FFL' (U+FB04)
            result += "FFL";
            break;
        case 0xFB05:        // 'LATIN SMALL LIGATURE LONG S T' (U+FB05)
        case 0xFB06:        // 'LATIN SMALL LIGATURE ST' (U+FB06)
            result += "ST";
            break;

        default:
            result += utf32_to_utf8(uppercase_utf32(c32));
            break;
        }
    }
    return result;
}


DEF_TEST_FUNC(eliza_uppercase_test)
{
    TEST_EQUAL(eliza_uppercase(""), "");
    TEST_EQUAL(eliza_uppercase("HELLO"), "HELLO");
    TEST_EQUAL(eliza_uppercase("Hello! How are you?"),
                               "HELLO. HOW ARE YOU.");
    TEST_EQUAL(eliza_uppercase("Æmilia, æsop & Phœbë"),
                               "ÆMILIA, ÆSOP & PHŒBË");
    TEST_EQUAL(eliza_uppercase("à â ç é è ê ë î ï ô ù û ü ÿ æ œ eﬃgy Straße"),
                               "À Â Ç É È Ê Ë Î Ï Ô Ù Û Ü Ÿ Æ Œ EFFIGY STRASSE");
    TEST_EQUAL(eliza_uppercase("Maroš Šefčovič"),
                               "MAROŠ ŠEFČOVIČ");
    TEST_EQUAL(eliza_uppercase("Сайфи Кудаш Гилемдар Зигандарович"),
                               "САЙФИ КУДАШ ГИЛЕМДАР ЗИГАНДАРОВИЧ");
    TEST_EQUAL(eliza_uppercase("¡pónk!"),
                               " PÓNK.");

    // 'RIGHT SINGLE QUOTATION MARK' (U+2019)
    TEST_EQUAL(eliza_uppercase("I’m depressed"), "I'M DEPRESSED");          // good
    // 'LEFT SINGLE QUOTATION MARK' (U+2018
    // 'RIGHT SINGLE QUOTATION MARK' (U+2019)
    TEST_EQUAL(eliza_uppercase("I'm ‘depressed’"), "I'M  DEPRESSED'");      // oh dear
    // 'QUOTATION MARK' (U+0022)
    TEST_EQUAL(eliza_uppercase("I'm \"depressed\""), "I'M  DEPRESSED ");    // good
    // 'GRAVE ACCENT' (U+0060) [backtick]
    TEST_EQUAL(eliza_uppercase("I'm `depressed`"), "I'M  DEPRESSED ");      // good
    // 'LEFT-POINTING DOUBLE ANGLE QUOTATION MARK' (U+00AB)
    // 'RIGHT-POINTING DOUBLE ANGLE QUOTATION MARK' (U+00BB)
    TEST_EQUAL(eliza_uppercase("I'm «depressed»"), "I'M  DEPRESSED ");      // good
    // 'SINGLE LOW-9 QUOTATION MARK' (U+201A)
    // 'SINGLE HIGH-REVERSED-9 QUOTATION MARK' (U+201B)
    TEST_EQUAL(eliza_uppercase("I'm ‚depressed‛"), "I'M  DEPRESSED ");      // good
    // 'LEFT DOUBLE QUOTATION MARK' (U+201C)
    // 'RIGHT DOUBLE QUOTATION MARK' (U+201D)
    TEST_EQUAL(eliza_uppercase("I'm “depressed”"), "I'M  DEPRESSED ");      // good
    // 'DOUBLE LOW-9 QUOTATION MARK' (U+201E)
    // 'DOUBLE HIGH-REVERSED-9 QUOTATION MARK' (U+201F)
    TEST_EQUAL(eliza_uppercase("I'm „depressed‟"), "I'M  DEPRESSED ");      // good
    // 'SINGLE LEFT-POINTING ANGLE QUOTATION MARK' (U+2039)
    // 'SINGLE RIGHT-POINTING ANGLE QUOTATION MARK' (U+203A)
    TEST_EQUAL(eliza_uppercase("I'm ‹depressed›"), "I'M  DEPRESSED ");      // good

    const std::string all_valid_bcd{
        "0123456789=\'+ABCDEFGHI.)-JKLMNOPQR$* /STUVWXYZ,("
    };
    TEST_EQUAL(eliza_uppercase(all_valid_bcd), all_valid_bcd);

    TEST_EQUAL(eliza_uppercase(
        "a"
        "\xCA\x92"),       // 'LATIN SMALL LETTER EZH' (U+0292)
        "A"
        "\xC6\xB7");       // 'LATIN CAPITAL LETTER EZH' (U+01B7)

    TEST_EQUAL(eliza_uppercase(
        "alpha"
        "\xCE\xB1"          // 'GREEK SMALL LETTER ALPHA' (U+03B1)
        "\xC9\x91"          // 'LATIN SMALL LETTER ALPHA' (U+0251)
        "\xC3\xA7"          // 'LATIN SMALL LETTER C WITH CEDILLA' (U+00E7)
        "\xEF\xBF\xBE"      // not a valid unicode character (U_FFFE)
        "\xEF\xBF\xBF"      // not a valid unicode character (U+FFFF)
        "\xF0\x90\x80\x80"  // 'LINEAR B SYLLABLE B008 A' (U+10000)
        "\xF0\x90\x80\x81"  // 'LINEAR B SYLLABLE B038 E' (U+10001)
        "\xF4\x8F\xBF\xBD"  // Unicode Character '<Plane 16 Private Use, Last>' (U+10FFFD)
        "\xEF\xBD\x9A"      // 'FULLWIDTH LATIN SMALL LETTER Z' (U+FF5A)
        "\xF0\x90\x91\x8F"  // 'DESERET SMALL LETTER EW' (U+1044F)
        "\xF0\x9E\xA5\x83"  // 'ADLAM SMALL LETTER SHA' (U+1E943)
        "\xF0\x9E\xA5\x9F"  // 'ADLAM INITIAL QUESTION MARK' (U+1E95F)
        "\xEA\x9E\xB7"      // 'LATIN SMALL LETTER OMEGA' (U+A7B7)
        "\xCF\x89"          // 'GREEK SMALL LETTER OMEGA' (U+03C9)
        "omega"),

        "ALPHA"
        "\xCE\x91"          // 'GREEK CAPITAL LETTER ALPHA' (U+0391)
        "\xE2\xB1\xAD"      // 'LATIN CAPITAL LETTER ALPHA' (U+2C6D)
        "\xC3\x87"          // 'LATIN CAPITAL LETTER C WITH CEDILLA' (U+00C7)
        "\xEF\xBF\xBE"      // not a valid unicode character
        "\xEF\xBF\xBF"      // not a valid unicode character
        "\xF0\x90\x80\x80"  // 'LINEAR B SYLLABLE B008 A' (U+10000)
        "\xF0\x90\x80\x81"  // 'LINEAR B SYLLABLE B038 E' (U+10001)
        "\xF4\x8F\xBF\xBD"  // Unicode Character '<Plane 16 Private Use, Last>' (U+10FFFD)
        "\xEF\xBC\xBA"      // 'FULLWIDTH LATIN CAPITAL LETTER Z' (U+FF3A)
        "\xF0\x90\x90\xA7"  // 'DESERET CAPITAL LETTER EW' (U+10427)
        "\xF0\x9E\xA4\xA1"  // 'ADLAM CAPITAL LETTER SHA' (U+1E921)
        "\xF0\x9E\xA5\x9F"  // 'ADLAM INITIAL QUESTION MARK' (U+1E95F)
        "\xEA\x9E\xB6"      // 'LATIN CAPITAL LETTER OMEGA' (U+A7B6)
        "\xCE\xA9"          // 'GREEK CAPITAL LETTER OMEGA' (U+03A9)
        "OMEGA");

    TEST_EQUAL(eliza_uppercase(
        "\xE2\x80\x93"      // 'EN DASH' (U+2013)
        "I'm not entirely certain"
        "\xE2\x80\x94"      // 'EM DASH' (U+2014)
        "maybe the nervousness was there before"
        ),
        ","                 // 'COMMA' (U+002C)
        "I'M NOT ENTIRELY CERTAIN"
        ","                 // 'COMMA' (U+002C)
        "MAYBE THE NERVOUSNESS WAS THERE BEFORE"
        );
}


// return numeric value of given s or -1
// e.g. to_int("2") -> 2, to_int("two") -> -1
int to_int(std::string_view s)
{
    if (s.empty())
        return -1;

    for (char c : s)
        if (c < '0' or c > '9')
            return -1;

    int result = 0;
    const auto [end_ptr, error_code] =
        std::from_chars(s.data(), s.data() + s.size(), result);

    // If the number is out of range, or anything else is wrong,
    // just return -1 "not a number."
    if (error_code != std::errc{} or end_ptr != s.data() + s.size())
        return -1;

    return result;
}

DEF_TEST_FUNC(to_int_test)
{
    TEST_EQUAL(to_int("0"), 0);
    TEST_EQUAL(to_int("1"), 1);
    TEST_EQUAL(to_int("2023"), 2023);

    TEST_EQUAL(to_int(""), -1);
    TEST_EQUAL(to_int("-42"), -1);
    TEST_EQUAL(to_int("int"), -1);

    static_assert(std::numeric_limits<int>::max() == 2147483647);
    TEST_EQUAL(to_int("2147483647"), 2147483647);
    TEST_EQUAL(to_int("2147483648"), -1);
}


#define TAG_SIX_CHAR_MATCHING_BEHAVIOR "USE_SIX_CHAR_MATCHING_BEHAVIOR"

// e.g. inlist("DEPRESSED", "(*SAD HAPPY DEPRESSED)") -> true
// e.g. inlist("FATHER", "(/FAMILY)") -> true (assuming tags("FAMILY") -> "... FATHER ...")
bool inlist(const std::string & word, std::string wordlist, const tagmap & tags)
{
    assert(!word.empty());

    auto six_char_matching_behavior = [&]() { // return true iff behavior enabled
        const auto t = tags.find(TAG_SIX_CHAR_MATCHING_BEHAVIOR);
        return t != tags.end() and t->second == stringlist{TAG_SIX_CHAR_MATCHING_BEHAVIOR};
    };

    if (wordlist.back() == ')')
        wordlist.pop_back();
    const char * cp = wordlist.data();
    if (*cp == '(')
        ++cp;
    while (*cp == ' ')
        ++cp;
    if (*cp == '*') { // (*SAD HAPPY DEPRESSED)
        ++cp;
        const stringlist s{split(std::string(cp))};
        if (six_char_matching_behavior()) { // (see test function for explanation)
            stringlist t;
            for (const auto word6 = word.substr(0, 6); const auto & w : s) {
                for (unsigned i = 0; i < w.size(); i += 6)
                    if (w.substr(i, 6) == word6)
                        return true;
            }
            return false;
        }
        else
            return std::find(s.begin(), s.end(), word) != s.end();
    }
    else if (*cp == '/') { // (/NOUN FAMILY)
        ++cp;
        const auto taglist{split(std::string(cp))};
        for (const auto & tag : taglist) {
            const auto t = tags.find(tag);
            if (t != tags.end()) {
                const stringlist & s{t->second};
                if (std::find(s.begin(), s.end(), word) != s.end())
                    return true;
            }
        }
    }
    return false;
}


DEF_TEST_FUNC(inlist_test)
{
    tagmap tags{ [] {
        tagmap tm;
        tm["FAMILY"] = {"MOTHER", "FATHER", "SISTER", "BROTHER", "WIFE", "CHILDREN"};
        tm["NOUN"] = {"MOTHER", "FATHER", "FISH", "FOUL"};
        return tm;
    }() };

    /* "A decomposition rule may contain a matching constituent of the form
        (/TAG1 TAG2 ...) which will match and isolate a word in the subject
        text having any one of the mentioned tags." [page 41] */

    TEST_EQUAL(inlist("MOTHER",     "(/FAMILY)",        tags), true);
    TEST_EQUAL(inlist("FATHER",     "(/FAMILY)",        tags), true);
    TEST_EQUAL(inlist("SISTER",     "(/FAMILY)",        tags), true);
    TEST_EQUAL(inlist("BROTHER",    "( / FAMILY )",     tags), true);
    TEST_EQUAL(inlist("WIFE",       "(/FAMILY)",        tags), true);
    TEST_EQUAL(inlist("CHILDREN",   "(/FAMILY)",        tags), true);
    TEST_EQUAL(inlist("FISH",       "(/FAMILY)",        tags), false);
    TEST_EQUAL(inlist("FOUL",       "(/FAMILY)",        tags), false);

    TEST_EQUAL(inlist("MOTHER",     "(/NOUN)",          tags), true);
    TEST_EQUAL(inlist("FATHER",     "(/NOUN)",          tags), true);
    TEST_EQUAL(inlist("SISTER",     "(/NOUN)",          tags), false);
    TEST_EQUAL(inlist("BROTHER",    "(/NOUN)",          tags), false);
    TEST_EQUAL(inlist("WIFE",       "(/NOUN)",          tags), false);
    TEST_EQUAL(inlist("CHILDREN",   "(/NOUN)",          tags), false);
    TEST_EQUAL(inlist("FISH",       "(/NOUN)",          tags), true);
    TEST_EQUAL(inlist("FOUL",       "(/NOUN)",          tags), true);

    TEST_EQUAL(inlist("MOTHER",     "(/NOUN FAMILY)",   tags), true);
    TEST_EQUAL(inlist("FATHER",     "(/NOUN FAMILY)",   tags), true);
    TEST_EQUAL(inlist("SISTER",     "(/NOUN FAMILY)",   tags), true);
    TEST_EQUAL(inlist("BROTHER",    "(/NOUN FAMILY)",   tags), true);
    TEST_EQUAL(inlist("WIFE",       "(/NOUN FAMILY)",   tags), true);
    TEST_EQUAL(inlist("CHILDREN",   "(/NOUN FAMILY)",   tags), true);
    TEST_EQUAL(inlist("FISH",       "(/NOUN FAMILY)",   tags), true);
    TEST_EQUAL(inlist("FOUL",       "(/ NOUN  FAMILY )",tags), true);

    TEST_EQUAL(inlist("MOTHER",     "(/NONEXISTANTTAG)",tags), false);
    TEST_EQUAL(inlist("MOTHER",     "(/NON FAMILY TAG)",tags), true);

    TEST_EQUAL(inlist("DEPRESSED",  "(/NOUN FAMILY)",           tags), false);
    TEST_EQUAL(inlist("SAD",        "(*SAD HAPPY DEPRESSED)",   tags), true);
    TEST_EQUAL(inlist("HAPPY",      "(*SAD HAPPY DEPRESSED)",   tags), true);
    TEST_EQUAL(inlist("DEPRESSED",  "(*SAD HAPPY DEPRESSED)",   tags), true);
    TEST_EQUAL(inlist("SAD",        "( * SAD HAPPY DEPRESSED )",tags), true);
    TEST_EQUAL(inlist("HAPPY",      "( * SAD HAPPY DEPRESSED )",tags), true);
    TEST_EQUAL(inlist("DEPRESSED",  "( * SAD HAPPY DEPRESSED )",tags), true);
    TEST_EQUAL(inlist("DRUNK",      "( * SAD HAPPY DEPRESSED )",tags), false);


    /*  In the conversations from the 1965 pilot study by Quarton, McGuire
        and Lorch the following results suggest that there is a bug in
        YMATCH such that the first six characters of the user input is
        compared with each 6-character chunk of the words in the multiple
        choice list.

      - The user input
            SOMETIMES I WONDER WHY I THINK THE WAY I DO
        produces the response
            WHEN YOU FEEL WONDER HOW ARE YOU EFFECTED
        which comes from the rule
            ((0 YOU 0(*HAPPY ELATED EXCITED GOOD WONDERFUL) 0)
                (WHEN YOU FEEL 4 HOW ARE YOU EFFECTED)
        suggesting that WONDER matched WONDER'FUL.

      - The user input
            IN THE PAST I HAVE ACTED UPON ASSUMPTIONS ABOUT OTHER PEOPLE'S FEELING S AND HAVE
                FOUND MYSELF TO BE WRONG. I TRY NOT TO MAKE THOSE HASTY ASSUMPTIONSANYMORE
        produces
            S IS A STRONGWORD , YOU MUST HAVE SOME INSIGHTS INTO WHY YOU FEEL SO STRONGLY
        which comes from
            ((0 YOU 0 (*VICIOUS HOSTILE MEAN ANGRY ENVIOUS FURIOUS BITTER) 0)
                (4 IS A STRONG WORD, YOU MUST HAVE SOME INSIGHTS INTO WHY YOU FEEL SO STRONGLY)
        suggesting that S matched VICIOU'S

      - The user input
            I SUPPOSE THE Y NEVER REALLY HATE THEIR PRAENTS, BUT I CAN' CALL A LAKE  LACK OF
                TRUST THE RELATIONSHIP",
        produces
            TELL ME MORE ABOUT YOUR FEELINGS OF BEING SAD
        which comes from
            ((0 YOU 0 (*SAD ASHAMED DEPRESSED UNHAPPY JURT INJURED SADDENED IRKED) 0)
                (TELL ME MORE ABOUT YOUR FEELINGS OF BEING SAD)
        suggesting that Y matched UNHAPP'Y

      - The user input
            BECAUSE AS MUCH AS I TELL MYSELF THIS WILL NOT HAPPEN I DO IT AGAIN IN AROUND A
                WEEK AFTER I HAVE SAID THAT I WOULDNT PLUS THERE IS MUCH TENSION E WITH SCHOOL
        produces
            E IS A STRONG WORD , YOU MUST HAVE SOME INSIGHTS INTO WHY YOU FEEL SO STRONGLY
        which comes from
            ((0 YOU 0 (*VICIOUS HOSTILE MEAN ANGRY ENVIOUS FURIOUS BITTER) 0)
                (4 IS A STRONG WORD, YOU MUST HAVE SOME INSIGHTS INTO WHY YOU FEEL SO STRONGLY)
        suggesting that E matched HOSTIL'E

      - The user input
            I COULD GO ON TALKING FOR EVER IF YOU D LET ME BUT I ENJOY AND PROGRESS IN
                THE INSIGTS THAT MAYN OTHER PEOPLE MAY HAVE. I THONK IT ADDS TO THE MEANINGULNESS
                OF THE CONVERSATION ... OF COURSE I STARTED OFF WITH THIS BASIC PREMISE THAT WE'RE
                HAVEING A CONVERSATION.... WHICH MAY BE INCORRECT.
        produces
            TELL ME MORE ABOUT YOUR FEELINGS OF BEING SAD
        which comes from
            ((0 YOU 0 (*SAD ASHAMED DEPRESSED UNHAPPY JURT INJURED SADDENED IRKED) 0)
                (TELL ME MORE ABOUT YOUR FEELINGS OF BEING SAD)
        suggesting that D matched ASHAME'D
     */
    TEST_EQUAL(inlist("WONDER",     "(*HAPPY ELATED EXCITED GOOD WONDERFUL)", tags), false);
    TEST_EQUAL(inlist("FUL",        "(*HAPPY ELATED EXCITED GOOD WONDERFUL)", tags), false);
    TEST_EQUAL(inlist("D",          "(*HAPPY ELATED EXCITED GOOD WONDERFUL)", tags), false);

    tags[TAG_SIX_CHAR_MATCHING_BEHAVIOR] = {TAG_SIX_CHAR_MATCHING_BEHAVIOR};
    TEST_EQUAL(inlist("WONDER",     "(*HAPPY ELATED EXCITED GOOD WONDERFUL)", tags), true);
    TEST_EQUAL(inlist("FUL",        "(*HAPPY ELATED EXCITED GOOD WONDERFUL)", tags), true);
    TEST_EQUAL(inlist("D",          "(*HAPPY ELATED EXCITED GOOD WONDERFUL)", tags), true);
    TEST_EQUAL(inlist("SAD",        "(*SAD HAPPY DEPRESSED)",   tags), true);
    TEST_EQUAL(inlist("HAPPY",      "(*SAD HAPPY DEPRESSED)",   tags), true);
    TEST_EQUAL(inlist("DEPRESSED",  "(*SAD HAPPY DEPRESSED)",   tags), true);
    TEST_EQUAL(inlist("SAD",        "( * SAD HAPPY DEPRESSED )",tags), true);
    TEST_EQUAL(inlist("HAPPY",      "( * SAD HAPPY DEPRESSED )",tags), true);
    TEST_EQUAL(inlist("DEPRESSED",  "( * SAD HAPPY DEPRESSED )",tags), true);
    TEST_EQUAL(inlist("DRUNK",      "( * SAD HAPPY DEPRESSED )",tags), false);
}


/*  return true iff words match pattern; if they match, matching_components
    are the actual matched words, one for each element of pattern

    e.g. match(tags, [0, YOU, (* WANT NEED), 0], [YOU, NEED, NICE, FOOD], mc) -> true
      with mc = [<empty>, YOU, NEED, NICE FOOD]

    Note that grouped words in pattern, such as (* WANT NEED), must be presented
    as a single stringlist entry. */

#ifdef RECURSIVE_MATCH
bool match(const tagmap & tags, stringlist pattern, stringlist words, stringlist & matching_components)
{
    matching_components.clear();
    if (pattern.empty())
        return words.empty();

    auto patword = pop_front(pattern);
    const int n = to_int(patword);
    if (n < 0) { // patword is e.g. "ARE" or "(*SAD HAPPY DEPRESSED)"
        if (words.empty())
            return false; // patword cannot match nothing
        std::string current_word = pop_front(words);
        if (patword.front() == '(') {
            // patword is a group, is current_word in that group?
            if (!inlist(current_word, patword, tags))
                return false;
        }
        else if (patword != current_word)
            return false; // patword is a single word and it doesn't match

        // so far so good; can we match remainder of pattern with remainder of words?
        stringlist mc;
        if (match(tags, pattern, words, mc)) {
            matching_components.push_back(current_word);
            matching_components.insert(matching_components.end(), mc.begin(), mc.end());
            return true;
        }
    }
    else if (n == 0) { // 0 matches zero or more of any words
        stringlist component;
        stringlist mc;
        for (;;) {
            if (match(tags, pattern, words, mc)) {
                matching_components.push_back(join(component));
                matching_components.insert(matching_components.end(), mc.begin(), mc.end());
                return true;
            }

            if (words.empty())
                return false;

            component.push_back(pop_front(words));
        }
    }
    else { // match exactly n of any words [page 38 (a)]
        if (words.size() < static_cast<size_t>(n))
            return false;
        stringlist component;
        for (int i = 0; i < n; ++i)
            component.push_back(pop_front(words));
        stringlist mc;
        if (match(tags, pattern, words, mc)) {
            matching_components.push_back(join(component));
            matching_components.insert(matching_components.end(), mc.begin(), mc.end());
            return true;
        }
    }
    return false;
}

#elif defined(NON_RECURSIVE_MATCH) // the non-recursive version

bool match(const tagmap & tags, const stringlist & pattern,
        const stringlist & words, stringlist & matching_components)
{
    matching_components.clear();

    struct variable_length_wildcard_record {
        variable_length_wildcard_record(int pattern_index = 0, int words_index = 0, int length = 0)
            : pattern_index(pattern_index), words_index(words_index), length(length)
        {}
        int pattern_index = 0;  // index of this wildcard in pat_array
        int words_index = 0;    // word_array index assigned as the start of this wildcard
        int length = 0;         // number of word_array cells assigned to this wildcard
    };
    std::deque<variable_length_wildcard_record> wildcards;
    std::vector<std::string> pat_array{ pattern.begin(), pattern.end() };
    std::vector<std::string> word_array{ words.begin(), words.end() };

    for (int p = 0, w = 0;;) {

        if (p < pat_array.size()) {
            int n = to_int(pat_array[p]);
            if (n == 0) { // pat_array[p] is a wildcard of any length
                // (assume initially that this wildcard consumes no words)
                wildcards.emplace_back(p++, w, 0);
                continue;
            }
            if (w < word_array.size()) {
                if (n > 0) { // pat_array[p] is a wildcard of specific length
                    ++p;
                    w += n;
                    if (w <= word_array.size())
                        continue;
                }
                else { // pat_array[p] is a literal or a list
                    if (pat_array[p].front() == '(') { // it's a list e.g. "(*SAD HAPPY)"
                        if (inlist(word_array[w], pat_array[p], tags)) {
                            p++;
                            w++;
                            continue;
                        }
                    }
                    else if (pat_array[p] == word_array[w]) { // it's a literal e.g. "ARE"
                        p++;
                        w++;
                        continue;
                    }
                }
            }
        }
        else if (w == word_array.size())
            break;  // simultaneously reached the end of both pattern and words;
                    // all the pattern consumed all the words => match successful

        // backtrack, if possible, and adjust the previous variable-length wildcard length
        for (;;) {
            if (wildcards.empty())
                return false;   // there are no (or no more) wildcards to adjust -
                                // the pattern does not match
            auto & current_wildcard = wildcards.back();
            current_wildcard.length++;
            if (current_wildcard.words_index + current_wildcard.length <= word_array.size())
                break;
            wildcards.pop_back();
        }
        p = wildcards.back().pattern_index + 1;
        w = wildcards.back().words_index + wildcards.back().length;
    }

    // we now know the lengths of all the variable-length wildcards
    // copy all parts to matching_components
    for (int p = 0, w = 0; p < pat_array.size(); ++p) {
        int part_length = 1;
        int n = to_int(pat_array[p]);
        if (n == 0) {
            assert(!wildcards.empty());
            assert(wildcards.front().words_index == w);
            part_length = wildcards.front().length;
            wildcards.pop_front();
        }
        else if (n > 1)
            part_length = n;
        assert(w + part_length <= word_array.size());

        stringlist part;
        for (int i = 0; i < part_length; ++i)
            part.emplace_back(word_array[w++]);
        matching_components.emplace_back(join(part));
    }    
    assert(wildcards.empty());

    return true;
}

#else // implementation similar to the SLIP YMATCH code

using vecstr = std::vector<std::string>;

/*  Match pat_array[p_begin..p_end) to word_array[w_begin...).
    These things must be true
      - the pattern segment may contain at most one 0-wildcard
      - if the segment contains a 0-wildcard it must be the first element
      - the segment must either be the last in the whole pattern or
        be followed by another segment that begins with a 0-wildcard
*/
bool xmatch(            // return true iff words matched pattern
    const tagmap & tags,
    const vecstr pat_array,
    const vecstr word_array,
    const int p_begin,  // index into pat_array where match pattern begins
    const int p_end,    // index into pat_array just after match pattern ends
    const int w_begin,  // index into word_array where pattern must begin matching
    const int fixed_len,// total number of words required to match non-0-wildcard part
    int & w_end,        // out: index into word_array just after pattern matching ended
    vecstr & result)    // out: matches will be written to result at [p_begin..p_end)
{
    if (word_array.size() - w_begin < fixed_len)
        return false;   // there are insufficient words to match the pattern

    int wildcard_len = 0;
    int wildcard_end = 0;

    const bool has_wildcard = to_int(pat_array[p_begin]) == 0;
    if (has_wildcard) {
        if (p_end == pat_array.size()) {
            // this is the last segment of the whole pattern: it must match
            // right up to the very last word
            wildcard_len = static_cast<int>(word_array.size()) - w_begin - fixed_len;
            // if it doesn't match at the end, it doesn't match at all
            wildcard_end = wildcard_len;
        }
        else {
            // this is not the last segment of the whole pattern: it must
            // consume the smallest number of words possible
            wildcard_len = 0;
            // work forwards from the minimum wildcard length to the maximum possible
            wildcard_end = static_cast<int>(word_array.size()) - w_begin - fixed_len;
        }
    }

    // loop until a match is found or all possible wildcard_len values have been tried
    for (;; ++wildcard_len) {
        int p = p_begin + has_wildcard;
        int w = w_begin + wildcard_len;

        // loop to match pattern at p to words at w
        // on exit, p == p_end implies success
        for (; p < p_end; ++p) {
            const int n = to_int(pat_array[p]);
            assert(n != 0);
            if (n > 0) { // pat_array[p] is a wildcard of specific length
                assert(w + n <= word_array.size());
                stringlist part;
                for (int i = 0; i < n; ++i)
                    part.emplace_back(word_array[w++]);
                result[p] = join(part);
            }
            else { // pat_array[p] is a literal or a list
                assert(w < word_array.size());
                if (pat_array[p].front() == '(') { // it's a list e.g. "(*SAD HAPPY)"
                    if (inlist(word_array[w], pat_array[p], tags))
                        result[p] = word_array[w++];
                    else
                        break;
                }
                else if (pat_array[p] == word_array[w]) // it's a literal e.g. "ARE"
                    result[p] = word_array[w++];
                else
                    break;
            }
        }
        if (p == p_end) {
            w_end = w;
            if (has_wildcard) {
                stringlist part;
                for (int i = 0; i < wildcard_len; ++i)
                    part.emplace_back(word_array[w_begin + i]);
                result[p_begin] = join(part);
            }
            return true;
        }
        if (wildcard_len == wildcard_end)
            break;
    }

    return false;
}


bool match(const tagmap & tags, const stringlist & pattern,
        const stringlist & words, stringlist & matching_components)
{
    matching_components.clear();

    std::vector<std::string> pat_array{ pattern.begin(), pattern.end() };
    std::vector<std::string> word_array{ words.begin(), words.end() };
    std::vector<std::string> matches(pat_array.size());

    int w = 0;
    for (int p_seg_end = 0; p_seg_end < pat_array.size(); ) {
        
        /*  locate the right boundary of the next anchor segment (an anchor
            segment extends from the end of the previous segment, or from the
            first element if this is the first segment, up to the end of the
            pattern, or the next 0-wildcard, whichever comes first) */
        int fixed_len = 0;
        int p = p_seg_end;
        for (; p_seg_end < pat_array.size(); ++p_seg_end) {
            const int n =  to_int(pat_array[p_seg_end]);
            if (n == 0) {           // element is a 0-wildcard
                if (p_seg_end > p)
                    break;          // this 0-wildcard isn't the first element
            }
            else if (n > 0)
                fixed_len += n;     // element is a fixed length wildcard, e.g. 3
            else
                ++fixed_len;        // element is a literal or (*...) or (/...)
        }

        /*  The current pattern segment is the half-open interval [p, p_seg_end).
            The segment always contains fixed size elements, unless there are
            no fixed size elements before the next 0-wildcard or the end of the
            pattern. If it contains a 0-wildcard that will be the first element.
            Following the wildcard (if present) will be only fixed sized elements
            (if any). I.e. the segment will have one of these three forms
                 (0)
                 (0 1 2 LITERAL (*LITERAL LITERAL) (/TAG TAG)), for example
                 (  1 2 LITERAL (*LITERAL LITERAL) (/TAG TAG)), for example
            Following this segment will either be a 0-wildcard or the end of the
            pattern. This segment must match the words at w. If the segment begins
            with a wildcard, then
              - if what follows this segment is a 0-wildcard, this segment must
                consume the smallest number of words possible
              - if what follows this segment is the pattern end, this segment must
                consume all the remaining words
            If the segment does not begin with a 0-wildcard it must consume the
            exact number of words described by the pattern elements. */

        if (!xmatch(tags, pat_array, word_array, p, p_seg_end, w, fixed_len, w, matches))
            return false;   // this segment didn't match the words
    }
    if (w < word_array.size())
        return false;       // the pattern did not consume all words

    for (auto & m : matches)
        matching_components.emplace_back(std::move(m));

    return true;
}

#endif


DEF_TEST_FUNC(match_test)
{
    stringlist words{ "HELLO" };
    stringlist pattern{ "HELLO" };
    stringlist expected{ "HELLO" };
    stringlist matching_components;
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "HELLO", "WORLD" };
    expected = { "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "HELLO", "1" };
    expected = { "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "1", "WORLD" };
    expected = { "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "1", "1" };
    expected = { "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "1" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "2" };
    expected = { "HELLO WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "3" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0" };
    expected = { "HELLO WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0", "1" };
    expected = { "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "1", "0" };
    expected = { "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0", "0" };
    expected = { "", "HELLO WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0", "WORLD" };
    expected = { "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "HELLO", "0" };
    expected = { "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0", "HELLO", "WORLD" };
    expected = { "", "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "HELLO", "WORLD", "0" };
    expected = { "HELLO", "WORLD", "" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0", "0", "1" };
    expected = { "", "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0", "0", "0" };
    expected = { "", "", "HELLO WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "HELLO", "0", "0" };
    expected = { "HELLO", "", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0", "HELLO", "0" };
    expected = { "", "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0", "WORLD", "0" };
    expected = { "HELLO", "WORLD", "" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0", "0", "WORLD" };
    expected = { "", "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "0", "0", "1" };
    expected = { "", "HELLO", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HELLO", "WORLD" };
    pattern = { "HELLO", "0", "0", "WORLD" };
    expected = { "HELLO", "", "", "WORLD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "'ELLO", "'ELLO" };
    pattern = { "0", "'ELLO" };
    expected = { "'ELLO", "'ELLO" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "'ELLO", "'ELLO" };
    pattern = { "0", "'ELLO", "0" };
    expected = { "", "'ELLO", "'ELLO" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    // test [0, YOU, (*WANT NEED), 0] matches [YOU, NEED, NICE, FOOD]
    words = { "YOU", "NEED", "NICE", "FOOD" };
    pattern = { "0", "YOU", "(*WANT NEED)", "0" };
    expected = { "", "YOU", "NEED", "NICE FOOD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    // test [0, 0, YOU, (*WANT NEED), 0] matches [YOU, WANT, NICE, FOOD]
    words = { "YOU", "WANT", "NICE", "FOOD" };
    pattern = { "0", "0", "YOU", "(*WANT NEED)", "0" };
    expected = {"", "", "YOU", "WANT", "NICE FOOD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    // test [1, (*WANT NEED), 0] matches [YOU, WANT, NICE, FOOD]
    words = { "YOU", "WANT", "NICE", "FOOD" };
    pattern = { "1", "(*WANT NEED)", "0" };
    expected = { "YOU", "WANT", "NICE FOOD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    // test [1, (*WANT NEED), 1] doesn't match [YOU, WANT, NICE, FOOD]
    words = { "YOU", "WANT", "NICE", "FOOD" };
    pattern = { "1", "(*WANT NEED)", "1" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    // test [1, (*WANT NEED), 2] matches [YOU, WANT, NICE, FOOD]
    words = { "YOU", "WANT", "NICE", "FOOD" };
    pattern = { "1", "(*WANT NEED)", "2" };
    expected = { "YOU", "WANT", "NICE FOOD" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    // test (0 YOUR 0 (* FATHER MOTHER) 0) matches
    // (CONSIDER YOUR AGED MOTHER AND FATHER TOO)
    /* "The above input text would have been decomposed precisely as stated
        above by the decomposition rule: (0 YOUR 0 (*FATHER MOTHER) 0) which,
        by virtue of the presence of "*" in the sublist structure seen above,
        would have isolated either the word "FATHER" or "MOTHER" (in that
        order) in the input text, whichever occurred first after the first
        appearance of the word "YOUR". -- Weizenbaum 1966, page 42
       What does "in that order" mean? */
    words = { "CONSIDER", "YOUR", "AGED", "MOTHER", "AND", "FATHER", "TOO" };
    pattern = { "0", "YOUR", "0", "(* FATHER MOTHER)", "0" };
    expected = { "CONSIDER", "YOUR", "AGED", "MOTHER", "AND FATHER TOO" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "MOTHER", "AND", "FATHER", "MOTHER" };
    pattern = { "0", "(* FATHER MOTHER)", "(* FATHER MOTHER)", "0" };
    expected = { "MOTHER AND", "FATHER", "MOTHER", "" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    // patterns don't require literals
    words = { "FIRST", "AND", "LAST", "TWO", "WORDS" };
    pattern = { "2", "0", "2" };
    expected = { "FIRST AND", "LAST", "TWO WORDS" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    // pointless but not prohibited
    words = { "THE", "NAME", "IS", "BOND", "JAMES", "BOND", "OR", "007", "IF", "YOU", "PREFER"};
    pattern = { "0", "0", "7" };
    expected = { "", "THE NAME IS BOND", "JAMES BOND OR 007 IF YOU PREFER" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    // how are ambiguous matches resolved?
    words = { "ITS", "MARY", "ITS", "NOT", "MARY", "IT", "IS", "MARY", "TOO" };
    pattern = { "0", "ITS", "0", "MARY", "1" };
    expected = { "", "ITS", "MARY ITS NOT MARY IT IS", "MARY", "TOO" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    // how are ambiguous matches resolved? ("I know that you know I hate you and I like you too") 
    words = { "YOU", "KNOW", "THAT", "I", "KNOW", "YOU", "HATE", "I", "AND", "YOU", "LIKE", "I", "TOO"};
    pattern = { "0", "YOU", "0", "I", "0" }; // from the I rule in the DOCTOR script
    expected = { "", "YOU", "KNOW THAT", "I", "KNOW YOU HATE I AND YOU LIKE I TOO" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    // A test pattern from the YMATCH function description in the SLIP manual
    words = { "MARY", "HAD", "A", "LITTLE", "LAMB", "ITS", "PROBABILITY", "WAS", "ZERO" };
    pattern = { "MARY", "2", "2", "ITS", "1", "0" };
    expected = { "MARY", "HAD A", "LITTLE LAMB", "ITS", "PROBABILITY", "WAS ZERO" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    /* There is an example in the SLIP manual:
       "X:RULE.(L1, L2, L3)
        This function combines the functions YMATCH and ASMBL as follows: the list L2
        is operated upon according to the specifications of L1 and produces the resulting
        list L3.
        The list L1 consists of two segments separated by an equal sign. The first segment
        specifies a rule for segmenting L2 and is composed according to the rules for the
        first argument of YMATCH. The second segment specifies a rule for assembling these
        segments into the list L3, and is composed according to the rules for the first
        argument of ASMBL.
        Example: RULE: (RUL, INPUT, OUTPUT). If INPUT is the sentence
            (MARY HAD A LITTLE LAMB ITS PROBABILITY WAS ZERO)
        and RUL is
            (1 0 2 ITS 0 = DID 1 HAVE A 3)
        then OUTPUT is constructed as follows:
            (DID MARY HAVE A LITTLE LAMB)"
        <https://www.google.co.uk/books/edition/University_of_Michigan_Executive_System/f7oSAQAAMAAJ>
    */
    // A test pattern from the RULE function description in the SLIP manual
    words = { "MARY", "HAD", "A", "LITTLE", "LAMB", "ITS", "PROBABILITY", "WAS", "ZERO" };
    pattern = { "1", "0", "2", "ITS", "0" };
    expected = { "MARY", "HAD A", "LITTLE LAMB", "ITS", "PROBABILITY WAS ZERO" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    // My understanding of the SLIP code is that the "ITS" term matches the
    // first ITS in the input, not the second, and I have confirmed this is
    // the case with the original ELIZA code on the 7094 emulator.
    words = { "MARY", "HAD", "A", "LITTLE", "LAMB", "ITS", "PROBABILITY", "AND", "ITS", "LIKELYHOOD", "WERE", "ZERO" };
    pattern = { "1", "0", "2", "ITS", "0" };
    expected = { "MARY", "HAD A", "LITTLE LAMB", "ITS", "PROBABILITY AND ITS LIKELYHOOD WERE ZERO" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    // The original ELIZA YMATCH has some issues: the following
    // test gives this incorrect output on the emulator:
    //   "MARY HAD A LITTLE LAMB ITS PROBABILITY AND ITS LIKELYHOOD WERE", "ZERO", "000000", "", "", ""
    words = { "MARY", "HAD", "A", "LITTLE", "LAMB", "ITS", "PROBABILITY", "AND", "ITS", "LIKELYHOOD", "WERE", "ZERO" };
    pattern = { "0", "1", "0", "1", "0", "1" };
    expected = { "", "MARY", "", "HAD", "A LITTLE LAMB ITS PROBABILITY AND ITS LIKELYHOOD WERE", "ZERO" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    // ...and fails to match the following at all:
    words = { "MARY", "HAD", "A", "LITTLE", "LAMB", "ITS", "PROBABILITY", "AND", "ITS", "LIKELYHOOD", "WERE", "ZERO" };
    pattern = { "0", "1", "0", "ITS", "0", "1" };
    expected = { "", "MARY", "HAD A LITTLE LAMB", "ITS", "PROBABILITY AND ITS LIKELYHOOD WERE", "ZERO" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    // Some more hit-and-miss results from the original ELIZA YMATCH:
    words = { "RED" };
    pattern = { "0", "0" };
    expected = { "", "RED" };                                                   // original gives "RED", "001001"
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "RED", "RED" };
    pattern = { "0", "0" };
    expected = { "", "RED RED" };                                               // original gives "RED RED", "" followed by a PROTECTION MODE VIOLATION AT 34624. crash
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "RED", "RED", "RED" };
    pattern = { "0", "0" };
    expected = { "", "RED RED RED" };                                           // original gives "RED RED RED", "000000"
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "GREEN" };
    pattern = { "GREEN", "0", "0" };
    expected = { "GREEN", "", "" };                                             // original gives "GREEN", "", ""
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "GREEN", "GREEN" };
    pattern = { "GREEN", "0", "0" };
    expected = { "GREEN", "", "GREEN" };                                        // original gives "GREEN", "GREEN", ""
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "GREEN", "GREEN", "GREEN" };
    pattern = { "GREEN", "0", "0" };
    expected = { "GREEN", "", "GREEN GREEN" };                                  // original gives "GREEN", "GREEN GREEN", ""
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "PINK" };
    pattern = { "0", "PINK", "0" };
    expected = { "", "PINK", "" };                                              // original gives "", "PINK", ""
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "PINK", "PINK" };
    pattern = { "0", "PINK", "0" };
    expected = { "", "PINK", "PINK" };                                          // original gives "", "PINK", "PINK"
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "PINK", "PINK", "PINK" };
    pattern = { "0", "PINK", "0" };
    expected = { "", "PINK", "PINK PINK" };                                     // original gives "", "PINK", "PINK PINK"
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "BLUE" };
    pattern = { "0", "0", "BLUE" };
    expected = { "", "", "BLUE" };                                              // original gives no match
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "BLUE", "BLUE" };
    pattern = { "0", "0", "BLUE" };
    expected = { "", "BLUE", "BLUE" };                                          // original gives no match
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "BLUE", "BLUE", "BLUE" };
    pattern = { "0", "0", "BLUE" };
    expected = { "", "BLUE BLUE", "BLUE" };                                     // original gives no match
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "YELLOW" };
    pattern = { "YELLOW", "0", "0", "YELLOW" };
    expected = { };                                                             // original gives no match
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);
    words = { "YELLOW", "YELLOW" };
    pattern = { "YELLOW", "0", "0", "YELLOW" };
    expected = { "YELLOW", "", "", "YELLOW" };                                  // original gives no match followed by PROTECTION MODE VIOLATION AT 34625. crash
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "YELLOW", "YELLOW", "YELLOW" };
    pattern = { "YELLOW", "0", "0", "YELLOW" };
    expected = { "YELLOW", "", "YELLOW", "YELLOW" };                            // original gives no match
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "YELLOW", "YELLOW", "YELLOW", "YELLOW" };
    pattern = { "YELLOW", "0", "0", "YELLOW" };
    expected = { "YELLOW", "", "YELLOW YELLOW", "YELLOW" };                     // original gives no match
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "ORANGE" };
    pattern = { "ORANGE", "0", "ORANGE", "0", "ORANGE" };
    expected = { };                                                             // original gives no match
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);
    words = { "ORANGE", "ORANGE" };
    pattern = { "ORANGE", "0", "ORANGE", "0", "ORANGE" };
    expected = { };                                                             // original gives no match
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);
    words = { "ORANGE", "ORANGE", "ORANGE" };
    pattern = { "ORANGE", "0", "ORANGE", "0", "ORANGE" };
    expected = { "ORANGE", "", "ORANGE", "", "ORANGE" };                        // original gives  "ORANGE", "", "ORANGE", "", "ORANGE"
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "ORANGE", "ORANGE", "ORANGE", "ORANGE" };
    pattern = { "ORANGE", "0", "ORANGE", "0", "ORANGE" };
    expected = { "ORANGE", "", "ORANGE", "ORANGE", "ORANGE" };                  // original gives  "ORANGE", "", "ORANGE", "", "ORANGE"
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "ORANGE", "ORANGE", "ORANGE", "ORANGE", "ORANGE" };
    pattern = { "ORANGE", "0", "ORANGE", "0", "ORANGE" };
    expected = { "ORANGE", "", "ORANGE", "ORANGE ORANGE", "ORANGE" };           // original gives  "ORANGE", "", "ORANGE", "", "ORANGE"
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "ORANGE", "ORANGE", "ORANGE", "ORANGE", "ORANGE", "ORANGE" };
    pattern = { "ORANGE", "0", "ORANGE", "0", "ORANGE" };
    expected = { "ORANGE", "", "ORANGE", "ORANGE ORANGE ORANGE", "ORANGE" };    // original gives  "ORANGE", "", "ORANGE", "", "ORANGE"
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);
    words = { "ORANGE", "THE", "RAIN", "ORANGE", "IN", "SPAIN", "ORANGE" };
    pattern = { "ORANGE", "0", "ORANGE", "0", "ORANGE" };
    expected = { "ORANGE", "THE RAIN", "ORANGE", "IN SPAIN", "ORANGE" };        // original gives  "ORANGE", "THE RAIN", "ORANGE", "IN SPAIN", "ORANGE"
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { };
    pattern = { };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { };
    pattern = { "0" };
    expected = { "" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "MARY", "HAD", "A", "LITTLE", "LAMB" };
    pattern = { "MARY", "HAD", "A", "LITTLE", "LAMB" };
    expected = { "MARY", "HAD", "A", "LITTLE", "LAMB" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "HAD", "MARY", "A", "LITTLE", "LAMB" };
    pattern = { "MARY", "HAD", "A", "LITTLE", "LAMB" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words = { "MARY", "HAD", "A", "LAMB" };
    pattern = { "MARY", "HAD", "A", "LITTLE", "LAMB" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words = { "MARY", "HAD", "A", "LITTLE", "LAMB", "CALLED", "WOOLY" };
    pattern = { "MARY", "HAD", "A", "LITTLE", "LAMB" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "WHEN", "WILL", "2", "MEET" };
    expected = { "WHEN", "WILL", "WE THREE", "MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "WHEN", "1", "2", "MEET" };
    expected = { "WHEN", "WILL", "WE THREE", "MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "1", "1", "2", "1" };
    expected = { "WHEN", "WILL", "WE THREE", "MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "3", "2" };
    expected = { "WHEN WILL WE", "THREE MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "3", "0" };
    expected = { "WHEN WILL WE", "THREE MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "5" };
    expected = { "WHEN WILL WE THREE MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "5" };
    expected = { "", "WHEN WILL WE THREE MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "5", "0" };
    expected = { "WHEN WILL WE THREE MEET", "" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "1", "0" };
    expected = { "WHEN", "WILL WE THREE MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1" };
    expected = { "WHEN WILL WE THREE", "MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "1", "1", "0" };
    expected = { "WHEN", "WILL", "WE THREE MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1", "0" };
    expected = { "", "WHEN", "WILL WE THREE MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1", "0", "1" };
    expected = { "", "WHEN", "WILL WE THREE", "MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1", "0", "1", "0" };
    expected = { "", "WHEN", "", "WILL", "WE THREE MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1", "0", "1", "0", "1" };
    expected = { "", "WHEN", "", "WILL", "WE THREE", "MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1", "0", "1", "0", "1", "0" };
    expected = { "", "WHEN", "", "WILL", "", "WE", "THREE MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1", "0", "1", "0", "1", "0", "1" };
    expected = { "", "WHEN", "", "WILL", "", "WE", "THREE", "MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1", "0", "1", "0", "1", "0", "1", "0" };
    expected = { "", "WHEN", "", "WILL", "", "WE", "", "THREE", "MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1", "0", "1", "0", "1", "0", "1", "0", "1" };
    expected = { "", "WHEN", "", "WILL", "", "WE", "", "THREE", "", "MEET" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1", "0", "1", "0", "1", "0", "1", "0", "1", "0" };
    expected = { "", "WHEN", "", "WILL", "", "WE", "", "THREE", "", "MEET", "" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "1", "0", "1", "0", "1", "0", "1", "0", "1", "0", "1" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "6" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "0", "6" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "6", "0" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words = { "WHEN", "WILL", "WE", "THREE", "MEET" };
    pattern = { "1", "WHEN", "0" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words =   { "IT'S", "MY", "EASTEREGG", "YUM" };
    pattern = { "1",    "1",  "1",         "0",  "1" };
    expected = { "IT'S", "MY", "EASTEREGG", "", "YUM" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words =   { "IT'S", "MY", "EASTEREGG", "YUM" };
    pattern = { "IT'S", "1",  "1",         "0",  "1" };
    expected = { "IT'S", "MY", "EASTEREGG", "", "YUM" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words =   { "IT'S", "MY", "EASTEREGG", "YUM" };
    pattern = { "1",    "MY", "1",         "0",  "1" };
    expected = { "IT'S", "MY", "EASTEREGG", "", "YUM" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words =   { "IT'S", "MY", "EASTEREGG", "YUM" };
    pattern = { "1",    "1",  "EASTEREGG", "0",  "1" };
    expected = { "IT'S", "MY", "EASTEREGG", "", "YUM" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words =   { "IT'S", "MY", "EASTEREGG", "YUM" };
    pattern = { "1",    "MY", "EASTEREGG", "0",  "1" };
    expected = { "IT'S", "MY", "EASTEREGG", "", "YUM" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words =   { "IT'S", "MY", "EASTEREGG", "YUM" };
    pattern = { "IT'S", "1",  "EASTEREGG", "0",  "1" };
    expected = { "IT'S", "MY", "EASTEREGG", "", "YUM" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words =   { "IT'S", "MY", "EASTEREGG", "YUM" };
    pattern = { "IT'S", "MY", "EASTEREGG", "0",  "1" };
    expected = { "IT'S", "MY", "EASTEREGG", "", "YUM" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words =   { "IT'S", "MY", "EASTEREGG", "YUM" };
    pattern = { "IT'S", "MY", "EASTEREGG", "YUM" };
    expected = { "IT'S", "MY", "EASTEREGG", "YUM" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words =   { "X", "X", "A", "X", "X", "A" };
    pattern = { "0", "A", "0", "A" };
    expected = { "X X", "A", "X X", "A" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words =   { "X", "X", "A", "X", "X", "A", "X", "X", "A" };
    pattern = { "0", "A", "0", "A" };
    expected = { "X X", "A", "X X A X X", "A" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words =   { "X", "X", "A", "X", "X", "A", "X", "X", "A" };
    pattern = { "0", "A", "0", "A", "0" };
    expected = { "X X", "A", "X X", "A", "X X A" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "MY", "FAIR", "LADY" };
    pattern = { "MY", "(*FAIR GOOD)", "LADY" };
    expected = { "MY", "FAIR", "LADY" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "MY", "GOOD", "LADY" };
    pattern = { "MY", "(*FAIR GOOD)", "LADY" };
    expected = { "MY", "GOOD", "LADY" };
    TEST_EQUAL(match({}, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "MY", "LADY" };
    pattern = { "MY", "(*FAIR GOOD)", "LADY" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    words = { "MY", "FAIR", "GOOD", "LADY" };
    pattern = { "MY", "(*FAIR GOOD)", "LADY" };
    expected = { };
    TEST_EQUAL(match({}, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);

    const tagmap tags{ [] {
        tagmap tm;
        tm["FAMILY"] = {"MOTHER", "FATHER"};
        tm["NOUN"] = {"MOTHER", "FATHER"};
        tm["BELIEF"] = {"FEEL"};
        return tm;
    }() };

    words = { "MY", "MOTHER", "LOVES", "ME" };
    pattern = { "0", "(/FAMILY)", "0" };
    expected = { "MY", "MOTHER", "LOVES ME" };
    TEST_EQUAL(match(tags, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "MY", "MOTHER", "LOVES", "ME" };
    pattern = { "0", "(/NOUN)", "0" };
    expected = { "MY", "MOTHER", "LOVES ME" };
    TEST_EQUAL(match(tags, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "MY", "MOTHER", "LOVES", "ME" };
    pattern = { "0", "(/BELIEF FAMILY)", "0" };
    expected = { "MY", "MOTHER", "LOVES ME" };
    TEST_EQUAL(match(tags, pattern, words, matching_components), true);
    TEST_EQUAL(matching_components, expected);

    words = { "MY", "MOTHER", "LOVES", "ME" };
    pattern = { "0", "(/BELIEF)", "0" };
    expected = { };
    TEST_EQUAL(match(tags, pattern, words, matching_components), false);
    TEST_EQUAL(matching_components, expected);
}


// return words constructed from given reassembly_rule and components
// e.g. reassemble([ARE, YOU, 1], [MAD, ABOUT YOU]) -> [ARE, YOU, MAD]
stringlist reassemble(const stringlist & reassembly_rule, const stringlist & components)
{
    stringlist result;
    for (const auto & r : reassembly_rule) {
        int n = to_int(r);
        if (n < 0)
            result.push_back(r);
        else if (n == 0 or static_cast<size_t>(n) > components.size()) {
            // index out of range should never happen because indexes
            // are checked when the script is processed
            result.emplace_back("HMMM");
        }
        else {
            const stringlist expanded{split(components[n - 1])};
            result.insert(result.end(), expanded.begin(), expanded.end());
        }
    }
    return result;
}


DEF_TEST_FUNC(reassemble_test)
{
    // A test pattern from the ASSMBL function description in the SLIP manual
    // (using above matching_components list)
    stringlist matching_components {
        "MARY", "HAD A", "LITTLE LAMB", "ITS", "PROBABILITY", "WAS ZERO"
    };
    stringlist reassembly_rule{ "DID", "1", "HAVE", "A", "3" };
    stringlist expected { "DID", "MARY", "HAVE", "A", "LITTLE", "LAMB" };
    TEST_EQUAL(reassemble(reassembly_rule, matching_components), expected);

    reassembly_rule = {"1", "1", "1"};
    expected = {"MARY", "MARY", "MARY"};
    TEST_EQUAL(reassemble(reassembly_rule, matching_components), expected);

    reassembly_rule = {"1", "-1", "1"};
    expected = {"MARY", "-1", "MARY"};
    TEST_EQUAL(reassemble(reassembly_rule, matching_components), expected);

    reassembly_rule = {"1", "0", "1"};
    expected = {"MARY", "HMMM", "MARY"};
    TEST_EQUAL(reassemble(reassembly_rule, matching_components), expected);

    reassembly_rule = {"1", "6", "1"};
    expected = {"MARY", "WAS", "ZERO", "MARY"};
    TEST_EQUAL(reassemble(reassembly_rule, matching_components), expected);

    reassembly_rule = {"1", "7", "1"};
    expected = {"MARY", "HMMM", "MARY"};
    TEST_EQUAL(reassemble(reassembly_rule, matching_components), expected);
}


// Return true iff all decimal numbers in the given reassembly rule are
// valid indexes into the decomposed parts defined by the given decomposition
// rule. If not, a suitable error message is returned in index_out_of_range_msg.
bool reassembly_indexes_valid(
    const stringlist & decomposition_rule,
    const stringlist & reassembly_rule,
    std::string & index_out_of_range_msg)
{
    index_out_of_range_msg.clear();
    const size_t last_dissassembly_part_index = decomposition_rule.size();
    for (const auto & r : reassembly_rule) {
        int n = to_int(r);
        if (n < 0)
            continue; // it's not an index
        if (n == 0 or static_cast<size_t>(n) > last_dissassembly_part_index) {
            index_out_of_range_msg = std::string("reassembly index '")
                + std::to_string(n)
                + "' out of range [1.."
                + std::to_string(last_dissassembly_part_index)
                + "]";
            return false;
        }
    }
    return true;
}


/*  last_chunk_as_bcd() -- What the heck?

    Very quick overview:

    ELIZA was written in SLIP for an IBM 7094. The character encoding used
    on the 7094 is called Hollerith (or BCD - see the hollerith_encoding
    table above). The Hollerith encoding uses 6 bits per character.
    The IBM 7094 machine word size is 36-bits.

    SLIP stores strings in SLIP cells. A SLIP cell consists of two
    adjacent machine words. The first word contains some type bits
    and two addresses, one pointing to the previous SLIP cell and
    the other pointing to the next SLIP cell. (The IBM 7094 had a
    32,768 word core store, so only 15 bits are required for an
    address. So two addresses fit into one 36-bit word with 6 bits
    spare.) The second word may carry the "datum." This is where
    the characters are stored.
    
    Each SLIP cell can store up to 6 6-bit Hollerith characters.

    If a string has fewer than 6 characters, the string is stored left-
    justified and space padded to the right.

    So for example, the string "HERE" would be stored in one SLIP cell,
    which would have the octal value 30 25 51 25 60 60.

    If a string has more than 6 characters, it is stored in successive
    SLIP cells. Each cell except the last has the sign bit set in the
    first word to indicated the string is continued in the next cell.

    So the word "INVENTED" would be stored in two SLIP cells, "INVENT"
    in the first and "ED    " in the second.

    In ELIZA, the user's input text is read into a SLIP list, each word
    in the sentence is in it's own cell, unless a word needs to be
    continued in the next cell because it's more than 6 characters long.

    When ELIZA chooses a MEMORY rule it hashes the last cell in the
    input sentence. That will be the last word in the sentence, or
    the last chunk of the last word, if the last word is more than
    6 characters long.

    This code doesn't use SLIP cells. A std::deque of std::string
    provided enough functionality to manage without SLIP. In this
    code, every word is contained in one std::string, no matter
    how long.

    Given the last word in a sentence, the last_chunk_as_bcd function
    will return the 36-bit Hollerith encoding of the word, appropriately
    space padded, or the last chunk of the word if over 6 characters long.
*/
uint_least64_t last_chunk_as_bcd(std::string s)
{
    uint_least64_t result = 0;

    auto append = [&](char c) {
        result <<= 6;
        if (hollerith_defined(c)) {
            /*  As spelled out above, to accurately reproduce the original
                ELIZA conversation we need to use the Hollerith encoding
                for the character. We can only do that if the character
                exists in the Hollerith character set. In this case it does. */
            const unsigned char uc{ static_cast<unsigned char>(c) };
            result |= hollerith_encoding[uc];
        }
        else {
            /*  Since this character is not in the Hollerith character set
                we are obviously not trying to reproduce an original ELIZA
                conversation. So the encoding we use doesn't matter. Just
                use the least-significant six bits of the character. */
            result |= static_cast<unsigned char>(c & 0x3F);
        }
    };

    int count = 0;
    if (!s.empty()) {
        for (auto c = std::next(s.begin(), ((s.length() - 1) / 6) * 6);
                c != std::end(s); ++c, ++count) {
            append(*c);
        }
    }
    while (count++ < 6)
        append(' ');

    return result;
}


DEF_TEST_FUNC(last_chunk_as_bcd_test)
{
                                                //  _ _ _ _ _ _
    TEST_EQUAL(last_chunk_as_bcd(""),             0606060606060ull);
                                                //  X _ _ _ _ _
    TEST_EQUAL(last_chunk_as_bcd("X"),            0676060606060ull);
                                                //  H E R E _ _
    TEST_EQUAL(last_chunk_as_bcd("HERE"),         0302551256060ull);
                                                //  A L W A Y S
    TEST_EQUAL(last_chunk_as_bcd("ALWAYS"),       0214366217062ull);
                                                //  E D _ _ _ _
    TEST_EQUAL(last_chunk_as_bcd("INVENTED"),     0252460606060ull);
                                                //  A B C D E F
    TEST_EQUAL(last_chunk_as_bcd("123456ABCDEF"), 0212223242526ull);

    // 'LATIN CAPITAL LETTER C WITH CEDILLA' (U+00C7) as UTF-8
    TEST_EQUAL(last_chunk_as_bcd("\xC3\x87"),     0030760606060ull);
}


/*
    "N1 : HASH.(D,N2)

    This function classifies D according to a pseudo-random scheme. The number
    of classes is 2^N2 where N2 is the second argument of the function. The
    value of the function is a pseudo-random number N1 in the range of
    0 to 2^N2-1."
    -- Documentation from University of Michigan Executive System for the
       IBM 7090, SLIP section, page 30


    The FORTRAN Assembly Program implementation of SLIP HASH from JW's
    MIT archive, with my comments in lowercase (I'm using 'N' to refer
    to the second HASH parameter rather than 'N2' in the above documentation
    because the latter is confusing):

             HASH   FAP
            ENTRY   HASH
    HASH    LDQ*    1,4                 load D into the MQ register
            CLA*    2,4                 load N into the AC (accumulator)
            STA     SHIFT               store N for later use by LLS instruction
            ARS     1                   AC = N/2
            STA     *+2                 store N/2 for use by next LLS instruction
            MPY*    1,4                 AC/MQ = D * D
            LLS     **                  shift AC/MQ left by N/2 bits
            STA     TEMP                store bits 21-35 of hash result in TEMP
            LDQ     =O777777777777      set all 36 bits in MQ (=O means octal)
            ZAC                         clear all 36 bits in accumulator
    SHIFT   LLS     **                  shift N bits from MQ into accumulator
            ANA     TEMP                and hashed value with accumulator
            TRA     3,4                 return to calling code; result in AC
    TEMP    PZE                         reserve one word for temp storage
            END

    There is documentation on FAP in
        Philip M. Sherman
        Programming and Coding the IBM 709-7090-7094 Computers
        John Wiley and Sons, 1963
        (Web search for ibm709.pdf)
    and
        University of Michigan Executive System for the IBM 7090 Computer
        September 1964
        In section THE 'UNIVERSITY OF MICHIGAN ASSEMBLY PROGRAM' ('UMAP')
        (Available online from Google Books.)

    The mnemonics used in HASH
        ANA = and to accumulator
        ARS = accumulator right shift
        CLA = clear AC and add (AC is the accumulator)
        LDQ = load MQ (MQ is the multiplier-quotient register)
        LLS = long left shift (AC/MQ shifted as if they were one register)
        MPY = multiply bits 1-35 of MQ with bits 1-35 of specified value
              to give a 72-bit result in AC/MQ and overflow bits P and Q
        PZE = prefix of plus zero (assembles a single machine word with a
              plus zero as its prefix)
        STA = store address; copy bits 21-35 in the AC (the 15 least-
              significant bits) to the specified location, leaving the
              other bits in the destination unchanged
        TRA = transfer to specified address (aka jump)
        ZAC = zero the accumulator

    Bits in an IBM 7090 instruction word are labelled
        S 1 2 3 4 5 6 7 8 9 10 11 12 .. 20 21 22 23 .. 33 34 35
        <--- operation code ---->          <---- address ----->
    Where S is the sign bit and bit 1 is the most-significant data bit

    FAP lines have the format

            <op>    <address>,<tag>,<decrement>

    In the <address> field, * means "present location," so STA *+2 means
    store accumulator to present location + 2.

    Also in the <address> field ** means value provided at run time.
    i.e. HASH uses self-modifying code.

    An <op> mnemonic followed by an asterisk indicates indirect addressing
    is to be used. The <tag> field specifies which of the 7090's three index
    registers, numbered 1, 2 and 4, is to be used. In this code it looks
    like index register 4 is some kind of stack frame pointer, so the
    parameters D and N and the return address are at offsets 1, 2 and 3
    respectively to the address stored in this index register.

    One thing to note: the datum may represent 6 6-bit characters,
    i.e. 36 bits. But the top bit of MQ and AC is the sign bit. So the
    top bit of the first character in the given D will be assumed to
    be a sign bit and will not be part of the 35-bit multiplication,
    except as a sign. The value of the HASH function is taken from the
    bits near the middle of D squared, so while N is small the loss
    of the top bit has no effect on the result.
*/

// Return an n-bit hash value for the given 36-bit datum d, for n in [0..15].
// Uses the von Neumann middle square method and recreates the SLIP HASH function.
int hash(uint_least64_t d, int n)
{
    /*  This code implements the SLIP HASH algorithm from the FAP
        code shown above.

        The function returns the middle n bits of d squared.
        This kind of hash is known as mid-square.

        The IBM 7094 uses sign-magnitude representation of integers:
        in a 36-bit integer, the most-significant bit is assumed to
        be the sign of the integer, and the least-significant 35-bits
        are assumed to be the magnitude of the integer. Therefore,
        in the SLIP HASH implementation only the least-significant
        35-bits of D are squared. When the datum holds six 6-bit
        characters the top bit of the first character in the given D
        will be assumed to be a sign bit and will not be part of
        the 35-bit multiplication (except as a sign).

        On the IBM 7094 multiplying two 35-bit numbers produces a
        70-bit result. In this code that 70-bit result will be
        truncated to 64-bits. (In C++, unsigned arithmetic overflow is
        not undefined behaviour, as it is for signed arithmetic.) If
        n is 15, the middle 15 bits of a 70-bit number are bits 42-28
        (bit 0 least significant), which is well within our 64-bit
        calculation. */
    assert(0 <= n and n <= 15);

    d &= 0x7FFFFFFFFULL;        // clear all but least significant 35 bits
    d *= d;                     // square it (any overflow may be safely ignored)
    d >>= 35 - n / 2;           // shift middle n bits to least significant bits
    return d & (1ULL << n) - 1; // clear all but least significant n bits
}

DEF_TEST_FUNC(hash_test)
{
    // The four real-world test cases

    /* 1. Weizenbaum stated this on page 38 of the 1966 CACM paper
    
            "As a particular key list structure is read the keyword K at its
            top is randomized (hashed) by a procedure that produces (currently)
            a 7 bit integer "i". The word "always", for example, yields the
            integer 14."

        text                                     "ALWAYS"
        left-justified, space padded to 6 chars  "ALWAYS"
        Hollerith encoded (octal)                21 43 66 21 70 62
        Test is                                  HASH(0214366217062, 7) == 14
        0214366217062 (octal) =                  0x463D91E32 (hexadecimal)
        input                                    0x463D91E32
        zero bit 35 (NB: bit 35 is already 0)    0x463D91E32
        squared                                  0x1345BA970EE053C1C4
        shift left by N / 2 bits (3 bits)        0x9A2DD4B877029E0E20
        discard the least significant 35 bits    0x1345BA970E
        least significant N bits (7 bits)        0xE
    */
    TEST_EQUAL(hash(0214366217062ull, 7), 14ull);

    /* 2. From published conversation in the CACM paper

        In the CACM published script, the MEMORY S-expression is

            (MEMORY MY
                (0 YOUR 0 = LETS DISCUSS FURTHER WHY YOUR 3)
                (0 YOUR 0 = EARLIER YOU SAID YOUR 3)
                (0 YOUR 0 = BUT YOUR 3)
                (0 YOUR 0 = DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR 3))

        In the CACM published conversation, the memory is formed
        by the input sentence

            "Well, my boyfriend made me come here."

        In the ELIZA code, these lines choose the MEMORY rule

            OR W'R KEYWRD .E. MEMORY                                     001220
             I=HASH.(BOT.(INPUT),2)+1                                    001230
             NEWBOT.(REGEL.(MYTRAN(I),INPUT,LIST.(MINE)),MYLIST)         001240

        That's the HASH of the BOT (last cell) of the user's INPUT sentence,
        with a 2-bit result. MYTRAN (containing the 4 MEMORY rules) is indexed
        on the value returned by HASH plus 1.

        Later, ELIZA says

            "DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR BOYFRIEND MADE YOU COME HERE"

        So, the value returned by HASH in this case must have been 3 in order
        to select the correct rule...

            (0 YOUR 0 = DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR 3)

        Hence this test: HASH of "HERE" must be 3.

        text                                     "HERE"
        left-justified, space padded to 6 chars  "HERE  "
        Hollerith encoded (octal)                30 25 51 25 60 60
        Test is                                  HASH(0302551256060, 2) == 3
        0302551256060 (octal) =                  0x615A55C30 (hexadecimal)
        zero bit 35 (NB: bit 35 is already 0)    0x615A55C30
        squared                                  0x250594DE2FD7128900
        shift left by N / 2 bits(1 bit)          0x4A0B29BC5FAE251200
        discard the least significant 35 bits    0x94165378B
        least significant N bits(2 bits)         0x3
    */
    TEST_EQUAL(hash(0302551256060ull, 2), 3ull);

    /* 3. Assumed from unpublished conversation dated 5 March 1965

        In an unpublished conversation, marked 5 March 1965, there are two memories
        recalled for ELIZA's responses

            "EARLIER YOU SAID YOUR WIFE WANTS KIDS"
        and
            "LETS DISCUSS FURTHER WHY YOUR FATHER TALKS ABOUT GRANDCHILDREN ALL THE TIME"

        The next two tests come from these via an analysis similar to the
        above for "HERE", plus some assumptions that the script used to
        generate these responses, which we don't have, is very similar to
        the published script.

        text                                     "KIDS"
        left-justified, space padded to 6 chars  "KIDS  "
        Hollerith encoded (octal)                42 31 24 62 60 60
        Test is                                  HASH(0423124626060, 2) == 1
        0423124626060 (octal) =                  0x899532C30 (hexadecimal)
        zero bit 35                              0x99532C30
        squared                                  0x5BD485D70EC08900
        shift left by N / 2 bits(1 bit)          0xB7A90BAE1D811200
        discard the least significant 35 bits    0x16F52175
        least significant N bits(2 bits)         0x1

        text                                     "TIME"
        left-justified, space padded to 6 chars  "TIME  "
        Hollerith encoded(octal)                 63 31 44 25 60 60
        Test is                                  HASH(0633144256060, 2) == 0
        0633144256060 (octal) =                  0xCD9915C30 (hexadecimal)
        zero bit 35                              0x4D9915C30
        squared                                  0x178572A252EF928900
        shift left by N / 2 bits (1 bit)         0x2F0AE544A5DF251200
        discard the least significant 35 bits    0x5E15CA894
        least significant N bits (2 bits)        0
    */
    TEST_EQUAL(hash(0423124626060ull, 2), 1ull);
    TEST_EQUAL(hash(0633144256060ull, 2), 0ull);


    // Real-world test cases from Rupert Lane's CTSS/7094 emulator running the
    // original SLIP hash function.
    {
        // These test values were obtained by running ELIZA in the emulator,
        // selecting to play .TAPE. 100, typing + to enter the CHANGE mode,
        // then typing DISPLA to dump the keywords and noting the bucket index.
        struct test_candidate {
            const char * word;
            int expected_hash_value;
        } tape_100[] = {
            { "NOONE",       0 },
            { "WIFE",        1 },
            { "I",           2 },
            { "CAN",         2 },
            { "BECAUSE",     3 },
            { "IF",          5 },
            { "CHILDREN",    5 },
            { "HOW",         6 },
            { "YES",         6 },
            { "ALWAYS",      7 },
            { "MY",          8 },
            { "YOU'RE",     11 },
            { "ARE",        12 },
            { "EVERYONE",   12 },
            { "MAYBE",      13 },
            { "YOU",        13 },
            { "AM",         16 },
            { "YOUR",       17 },
            { "PERHAPS",    18 },
            { "MYSELF",     19 },
            { "BROTHER",    21 },
            { "WHAT",       21 },
            { "MOTHER",     22 },
            { "SISTER",     22 },
            { "NO",         24 },
            { "I'M",        25 },
            { "WHY",        27 },
            { "NOBODY",     27 },
            { "FATHER",     28 },
            { "WHEN",       29 },
            { "WAS",        29 },
            { "ME",         29 },
            { "YOURSELF",   30 },
            { "WERE",       31 },
            { "EVERYBODY",  31 }
        };

        // for each test case...
        for (const auto [word, expected_hash_value] : tape_100) {
            uint_least64_t bcd_encoded_word = 0;
            const char * c = word;
            // BCD encode the first six characters of the space-padded test word...
            for (int i = 0; i < 6; ++i) {
                bcd_encoded_word <<= 6;
                if (*c) {
                    assert(hollerith_defined(*c));
                    bcd_encoded_word |= hollerith_encoding[static_cast<unsigned char>(*c++)];
                }
                else
                    bcd_encoded_word |= hollerith_encoding[static_cast<unsigned char>(' ')];
            }
            // test we get the expected 5-bit hash value
            TEST_EQUAL(hash(bcd_encoded_word, 5), expected_hash_value);
        }
    }


    // More real-world test cases from Rupert Lane's emulated ELIZA,
    // confirmed by giving the inputs "my purpose",... to ELIZA running
    // .TAPE. 100 and waiting for the memory to be produced.
    TEST_EQUAL(hash(last_chunk_as_bcd("PURPOSE"),         2), 1ull);
    TEST_EQUAL(hash(last_chunk_as_bcd("DEVONSHIRE"),      2), 0ull);
    TEST_EQUAL(hash(last_chunk_as_bcd("PREDICAMENT"),     2), 3ull);
    TEST_EQUAL(hash(last_chunk_as_bcd("EXECUTIONERS"),    2), 3ull);
    TEST_EQUAL(hash(last_chunk_as_bcd("GLOUCESTERSHIRE"), 2), 2ull);


    // The rest are made up

    // HASH(0777777777777, 7)
    // input                                   0xFFFFFFFFF (36 significant bits)
    // zero bit 35                             0x7FFFFFFFF (35 significant bits)
    // squared                                 0x3FFFFFFFF000000001 (70 significant bits)
    // shift left by N / 2 bits (3 bits)       0x1FFFFFFFF8000000008 (73 significant bits)
    // discard the least significant 35 bits   0x3FFFFFFFF0 (38 significant bits)
    // least significant N bits (7 bits)       0x70
    TEST_EQUAL(hash(0777777777777ull, 7), 0x70ull);

    // HASH(0777777777777, 15)
    // input                                   0xFFFFFFFFF
    // zero bit 35                             0x7FFFFFFFF
    // squared                                 0x3FFFFFFFF000000001
    // shift left by N / 2 bits (7 bits)       0X1FFFFFFFF80000000080
    // discard the least significant 35 bits   0x3FFFFFFFF00
    // least significant N bits (15 bits)      0x7F00
    TEST_EQUAL(hash(0777777777777ull, 15), 0x7F00ull);

    // HASH(0x555555555, 15)
    // input                                   0x555555555
    // zero bit 35                             0x555555555
    // squared                                 0x1C71C71C6E38E38E39
    // shift left by N / 2 bits (7 bits)       0xE38E38E371C71C71C80
    // discard the least significant 35 bits   0x1C71C71C6E3
    // least significant N bits (15 bits)      0x46E3
    TEST_EQUAL(hash(0x555555555ull, 15), 0x46E3ull);

    // HASH(0xF0F0F0F0F, 15)
    // input                                   0xF0F0F0F0F
    // zero bit 35                             0x70F0F0F0F
    // squared                                 0x31D3B5977886A4C2E1
    // shift left by N / 2 bits (7 bits)       0x18E9DACBBC4352617080
    // discard the least significant 35 bits   0x31D3B597788
    // least significant N bits (15 bits)      0x7788
    TEST_EQUAL(hash(0xF0F0F0F0Full, 15), 0x7788ull);

    // HASH("ALWAYS", 15) = HASH(0214366217062, 15)
    // input                                   0x463D91E32
    // zero bit 35 (NB: bit 35 is already 0)   0x463D91E32
    // squared                                 0x1345BA970EE053C1C4
    // shift left by N / 2 bits (7 bits)       0x9A2DD4B877029E0E200
    // discard the least significant 35 bits   0x1345BA970EE
    // least significant N bits (15 bits)      0x70EE
    TEST_EQUAL(hash(0214366217062ull, 15), 0x70EEull);

    // HASH("TIME  ", 15) = HASH(0633144256060, 15)
    // input                                   0xCD9915C30
    // zero bit 35                             0x4D9915C30
    // squared                                 0x178572A252EF928900
    // shift left by N / 2 bits (7 bit)        0xBC2B9512977C9448000
    // discard the least significant 35 bits   0x178572A252E
    // least significant N bits (15 bits)      0x252E
    TEST_EQUAL(hash(0633144256060ull, 15), 0x252Eull);

    TEST_EQUAL(hash(0ull, 7), 0);
}


/*  The ELIZA script contains the opening_remarks followed by rules.
    (The formal syntax is given in the elizascript namespace below.)
    There are two types of rule: keyword_rule and memory_rule. They
    are represented by the following classes. */

// interface and data shared by both rules
class rule_base {
public:
    rule_base() = default;

    rule_base(const std::string & keyword, const std::string & word_substitution, int precedence)
        : keyword_(keyword), word_substitution_(word_substitution), precedence_(precedence)
    {}

    virtual ~rule_base() = default;


    void set_keyword(const std::string & keyword) { keyword_ = keyword; }

    void add_transformation_rule(const stringlist & decomposition,
        const std::vector<stringlist> & reassembly_rules)
    {
        trans_.emplace_back(decomposition, reassembly_rules);
    }

    int precedence() const { return precedence_; }
    std::string keyword() const { return keyword_; }


    enum class action {
        inapplicable,   // no transformation could be performed
        complete,       // transformation of input is complete
        newkey,         // request caller try next keyword in keystack
        linkkey         // request caller try returned keyword
    };

    // replace 'word' with substitute specified by script rule, if any
    virtual action apply_word_substitution(std::string & word)
    {
        if (word_substitution_.empty() or word != keyword_)
            return action::inapplicable;
        word = word_substitution_;
        return action::complete;
    }

    // replace 'word' with substitute specified by script rule, if any
    virtual std::string word_substitute(const std::string & word) const
    {
        if (word_substitution_.empty() or word != keyword_)
            return word;
        return word_substitution_;
    }

    // return true iff this rule has whole-sentence transformation rules associated with it
    virtual bool has_transformation() const { return false; }

    // use this rule's decomposition/reassembly rules to transform given 'words'
    virtual action apply_transformation(stringlist & /*words*/,
        const tagmap & /*tags*/, std::string & /*link_keyword*/)
    {
        return action::inapplicable;
    }

    virtual stringlist dlist_tags() const { return stringlist(); }

    virtual std::string to_string() const = 0;

    virtual std::string trace() const { return std::string(); }

protected:
    std::string keyword_;           // the word that triggers this rule
    std::string word_substitution_; // the word that is to replace the keyword, if any
    int precedence_{ 0 };           // the highest priority rule is selected first

    struct transform {              // decomposition and associated reassembly rules
        stringlist decomposition;
        std::vector<stringlist> reassembly_rules;
        unsigned next_reassembly_rule{ 0 };
        transform() = default;
        transform(const stringlist & decomposition,
            const std::vector<stringlist> & reassembly_rules)
            : decomposition(decomposition), reassembly_rules(reassembly_rules)
        {}
    };
    std::vector<transform> trans_;  // transformations associated with this rule
};


std::string rule_base::to_string() const
{
    return std::string();
}


// map keyword -> transformation rule
using rulemap = std::map<std::string, std::shared_ptr<rule_base>>;

// The NONE rule is a special-case that cannot match any user input text
const std::string special_rule_none{"zNONE"};

// to differentiate trace text from conversation text
const std::string trace_prefix{" | "};


/* e.g.
    (MEMORY MY
        (0 YOUR 0 = LETS DISCUSS FURTHER WHY YOUR 3)
        (0 YOUR 0 = EARLIER YOU SAID YOUR 3)
        (0 YOUR 0 = BUT YOUR 3)
        (0 YOUR 0 = DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR 3))
*/
class rule_memory : public rule_base {
public:
    rule_memory() = default;

    explicit rule_memory(const std::string & keyword)
        : rule_base(keyword, "", 0)
    {}

    bool empty() const { return keyword_.empty() or trans_.empty(); }

    void create_memory(const std::string & keyword, const stringlist & words, const tagmap & tags)
    {
        if (keyword != keyword_)
            return;

        if (words.empty()) {
            trace_ << trace_prefix
                   << "cannot form new memory: input is empty so cannot select MEMORY rule\n";
            return;
        }

        // JW says rules are selected at random [page 41 (f)]
        // But the ELIZA code shows that rules are actually selected via a HASH
        // function on the last word of the user's input text.
        assert(trans_.size() == num_transformations);
        const auto & transformation = trans_[hash(last_chunk_as_bcd(words.back()), 2)];

        stringlist constituents;
        if (!match(tags, transformation.decomposition, words, constituents)) {
            trace_ << trace_prefix
                   << "cannot form new memory: decomposition pattern ("
                   << join(transformation.decomposition)
                   << ") does not match user text\n";
            return;
        }

        const auto new_memory{join(reassemble(transformation.reassembly_rules[0], constituents))};
        trace_ << trace_prefix << "new memory: " << new_memory << '\n';
        memories_.push_back(new_memory);
    }

    // return true iff we have at least one saved memory
    bool memory_exists() const
    {
        return !memories_.empty();
    }

    // return the next saved memory in the queue; remove it from the queue
    std::string recall_memory()
    {
        return memories_.empty() ? "" : pop_front(memories_);
    }

    virtual std::string to_string() const
    {
        std::string sexp("(MEMORY ");
        sexp += keyword_;
        for (const auto & k : trans_) {
            sexp += "\n    (" + join(k.decomposition);
            sexp += " = " + join(k.reassembly_rules[0]) + ")";
        }
        sexp += ")\n";
        return sexp;
    }

    virtual void clear_trace()
    {
        trace_.str("");
    }
    virtual std::string trace() const
    {
        return trace_.str();
    }
    std::string trace_memory_stack() const
    {
        std::stringstream s;
        if (memories_.empty())
            s << trace_prefix << "memory queue: <empty>\n";
        else {
            s << trace_prefix << "memory queue:\n";
            for (auto m : memories_)
                s << trace_prefix << "  " << m << "\n";
        }
        return s.str();
    }

    // the MEMORY rule must have this number of transformations
    static constexpr int num_transformations = 4;

private:
    stringlist memories_;
    std::stringstream trace_;
};


/* e.g.
    (MY = YOUR 2
        ((0 YOUR 0 (/FAMILY) 0)
            (TELL ME MORE ABOUT YOUR FAMILY)
            (WHO ELSE IN YOUR FAMILY 5)
            (YOUR 4)
            (WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR 4))
        ((0 YOUR 0)
            (YOUR 3)
            (WHY DO YOU SAY YOUR 3)
            (DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU)
            (IS IT IMPORTANT TO YOU THAT 2 3)))
*/
class rule_keyword : public rule_base {
public:
    rule_keyword() = default;

    rule_keyword(
        const std::string & keyword,
        const std::string & word_substitution,
        int precedence,
        const stringlist & tags,
        const std::string & link_keyword)
        : rule_base(keyword, word_substitution, precedence),
        tags_(tags), link_keyword_(link_keyword)
    {}

    stringlist dlist_tags() const { return tags_; }

    virtual bool has_transformation() const
    {
        return !trans_.empty() or !link_keyword_.empty();
    }

    virtual action apply_transformation(
        stringlist & words, const tagmap & tags, std::string & link_keyword)
    {
        trace_begin(words);
        stringlist constituents;
        auto rule = trans_.begin();
        while (rule != trans_.end() and !match(tags, rule->decomposition, words, constituents))
            ++rule;
        if (rule == trans_.end()) {
            if (link_keyword_.empty()) {
                trace_nomatch();
                return action::inapplicable; // [page 39 (f)] should not happen?
            }
            trace_reference(link_keyword_);
            link_keyword = link_keyword_;
            return action::linkkey;
        }
        trace_decomp(rule->decomposition, constituents);

        // get the next reassembly rule to be used for this decomposition rule
        stringlist& reassembly_rule = rule->reassembly_rules[rule->next_reassembly_rule];
        trace_reassembly(reassembly_rule);

        // update the reassembly rule index so that they all get cycled through
        rule->next_reassembly_rule++;
        if (rule->next_reassembly_rule == rule->reassembly_rules.size())
            rule->next_reassembly_rule = 0;

        // is it the special-case reassembly rule (NEWKEY)?
        if (reassembly_rule.size() == 1 and reassembly_rule[0] == "NEWKEY")
            return action::newkey; // yes, try the next highest priority keyword, if any

        // is it the special-case reassembly rule (=XXXX)?
        if (reassembly_rule.size() == 2 and reassembly_rule[0].size() == 1 and reassembly_rule[0][0] == '=') {
            link_keyword = reassembly_rule[1];
            return action::linkkey; // yes, try the specified keyword
        }

        // is it the special-case reassembly rule (PRE (reassembly) (=reference))
        // (note: this is the only reassembly_rule that is still in a list)
        if (!reassembly_rule.empty() and reassembly_rule[0] == "(") {
            auto r = std::next(reassembly_rule.begin(), 3); // skip '(', 'PRE', '('
            stringlist reassembly;
            while (*r != ")")
                reassembly.push_back(*r++);
            words = reassemble(reassembly, constituents);
            r += 3; // skip ')', '(' and '='
            link_keyword = *r;
            return action::linkkey;
        }

        // use the selected reassembly rule and decomposition components
        // to construct a response sentence
        words = reassemble(reassembly_rule, constituents);
        return action::complete;
    }

    virtual std::string to_string() const
    {
        std::string sexp("(");
        sexp += (keyword_ == elizalogic::special_rule_none) ? "NONE" : keyword_;

        if (!word_substitution_.empty())
            sexp += " = " + word_substitution_;

        if (!tags_.empty())
            sexp += " DLIST(" + join(tags_) + ")";

        if (precedence_ > 0)
            sexp += " " + std::to_string(precedence_);

        for (const auto & k : trans_) {
            sexp += "\n    ((" + join(k.decomposition) + ")";
            for (auto r : k.reassembly_rules) {
                if (r.empty())
                    sexp += "\n        ()";
                else if (r[0] == "(")
                    sexp += "\n        " + join(r); // it's a PRE rule
                else if (r[0] == "=") {
                    r.pop_front();
                    sexp += "\n        (=" + join(r) + ")"; // it's a reference =XXX
                }
                else
                    sexp += "\n        (" + join(r) + ")";
            }
            sexp += ")";
        }

        if (!link_keyword_.empty())
            sexp += "\n    (=" + link_keyword_ + ")";

        sexp += ")\n";
        return sexp;
    }

    virtual std::string trace() const
    {
        return trace_.str();
    }

private:
    stringlist tags_;
    std::string link_keyword_;

    std::stringstream trace_;
    void trace_begin(const stringlist & words) {
        trace_.str("");
        trace_
            << trace_prefix << "selected keyword: " << keyword_ << '\n'
            << trace_prefix << "input: " << join(words) << '\n';
    }
    void trace_nomatch() {
        trace_ << trace_prefix << "ill-formed script? No decomposition rule matches\n";
    }
    void trace_reference(const std::string & ref) {
        trace_ << trace_prefix << "reference to equivalence class: " << ref << '\n';
    }
    void trace_decomp(const stringlist & d, const stringlist & constituents) {
        trace_ << trace_prefix << "matching decompose pattern: (" << join(d) << ")\n";
        trace_ << trace_prefix << "decomposition parts: ";
        for (int id = 1; const auto & c : constituents) {
            if (id > 1)
                trace_ << ", ";
            trace_ << id++ << ":\"" << c << '"';
        }
        trace_ << '\n';
    }
    void trace_reassembly(const stringlist & r) {
        trace_ << trace_prefix << "selected reassemble rule: (" << join(r) << ")\n";
    }
};


// collect all tags from any of the given rules that have them into a tagmap
tagmap collect_tags(const rulemap & rules)
{
    tagmap tags;
    for (const auto & tag : rules) {
        stringlist keyword_tags(tag.second->dlist_tags());
        for (auto t : keyword_tags) {
            if (t == "/")
                continue;
            if (t.size() > 1 and t.front() == '/')
                pop_front(t);
            tags[t].push_back(tag.second->keyword());
        }
    }
    return tags;
}


template<typename T>
auto get_rule(rulemap & rules, const std::string & keyword)
{
    auto rule = rules.find(keyword);
    if (rule == rules.end()) {
        std::string msg("script error: missing keyword ");
        msg += keyword;
        throw std::runtime_error(msg);
    }
    auto castrule = std::dynamic_pointer_cast<T>(rule->second);
    if (!castrule) {
        std::string msg("internal error for keyword ");
        msg += keyword;
        throw std::runtime_error(msg);
    }
    return castrule;
}


// return true iff given c is delimiter (see delimiter())
bool delimiter_character(char c)
{
    return c == ',' or c == '.';
};


// Return given string s split into a list of "words."
// A word in s is any sequence of one or more non-space characters.
// Any single character that also appears in given punctuation
// is also considered a separate word.
// e.g. split_user_input("ONE   ABUTMENT, BUT THREE.", ",.")
//          -> ["ONE", "ABUTMENT", ",", "BUT", "THREE", "."]
stringlist split_user_input(const std::string & s, const std::string & punctuation)
{
    stringlist result;
    std::string word;
    for (auto ch : s) {
        if (ch == ' ' or std::find(punctuation.begin(), punctuation.end(), ch) != punctuation.end()) {
            if (!word.empty()) {
                result.push_back(word);
                word.clear();
            }
            if (ch != ' ')
                result.emplace_back(1, ch);
        }
        else
            word.push_back(ch);
    }
    if (!word.empty())
        result.push_back(word);
    return result;
}


DEF_TEST_FUNC(split_user_input_test)
{
    TEST_EQUAL(split_user_input("ONE   TWO, THREE,, DON'T.", ",."),
                    stringlist({ "ONE", "TWO", ",", "THREE", ",", ",", "DON'T", "." }));

    TEST_EQUAL(split_user_input(" ONE TWO, THREE,, DON'T. ", ",."),
                    stringlist({ "ONE", "TWO", ",", "THREE", ",", ",", "DON'T", "." }));

    TEST_EQUAL(split_user_input(" ONE TWO, THREE,, DON'T. ", ",.'"),
                    stringlist({ "ONE", "TWO", ",", "THREE", ",", ",", "DON", "'", "T", "." }));

    TEST_EQUAL(split_user_input("ONE   ABUTMENT, BUT THREE.", ",."),
                    stringlist({"ONE", "ABUTMENT", ",", "BUT", "THREE", "."}));

    TEST_EQUAL(split_user_input("ONE   ABUTMENT, BUT THREE.", "."),
                    stringlist({"ONE", "ABUTMENT,", "BUT", "THREE", "."}));

    TEST_EQUAL(split_user_input("ONE   ABUTMENT, BUT THREE.", ""),
                    stringlist({"ONE", "ABUTMENT,", "BUT", "THREE."}));
}


class tracer {
public:
    virtual ~tracer() = 0;
    virtual void begin_response(const stringlist & /*words*/) = 0;
    virtual void limit(int /*limit*/, const std::string & /*built_in_msg*/) = 0;
    virtual void discard_subclause(const std::string & /*text*/) = 0;
    virtual void word_substitution(const std::string & /*word*/, const std::string & /*substitute*/) = 0;
    virtual void create_memory(const std::string & /*text*/) = 0;
    virtual void using_memory(const std::string & /*script*/) = 0;
    virtual void subclause_complete(
        const std::string & /*subclause*/,
        const stringlist & /*keystack*/,
        const rulemap & /*rules*/ ) = 0;
    virtual void unknown_key(const std::string & /*keyword*/, bool /*use_nomatch_msg*/) = 0;
    virtual void decomp_failed(bool /*use_nomatch_msg*/) = 0;
    virtual void newkey_failed(const std::string & /*response_source*/) = 0;
    virtual void transformation_limit(size_t /*limit*/) = 0;
    virtual void transform(const std::string & /*text*/, const std::string & /*script*/) = 0;
    virtual void memory_stack(const std::string & /*text*/) = 0;
    virtual void pre_transform(const std::string & /*keyword*/, const stringlist & /*words*/) = 0;
    virtual void using_none(const std::string & /*script*/, bool /*success*/) = 0;
};

tracer::~tracer() = default;


class null_tracer : public tracer {
public:
    virtual ~null_tracer() = default;
    virtual void begin_response(const stringlist & /*words*/) {}
    virtual void limit(int /*limit*/, const std::string & /*built_in_msg*/) {}
    virtual void discard_subclause(const std::string & /*text*/) {}
    virtual void word_substitution(const std::string & /*word*/, const std::string & /*substitute*/) {}
    virtual void create_memory(const std::string & /*text*/) {}
    virtual void using_memory(const std::string & /*script*/) {}
    virtual void subclause_complete(
        const std::string & /*subclause*/,
        const stringlist & /*keystack*/,
        const rulemap & /*rules*/ ) {}
    virtual void unknown_key(const std::string & /*keyword*/, bool /*use_nomatch_msg*/) {}
    virtual void decomp_failed(bool /*use_nomatch_msg*/) {}
    virtual void newkey_failed(const std::string & /*response_source*/) {}
    virtual void transformation_limit(size_t /*limit*/) {}
    virtual void transform(const std::string & /*text*/, const std::string & /*script*/) {}
    virtual void memory_stack(const std::string & /*text*/) {}
    virtual void pre_transform(const std::string & /*keyword*/, const stringlist & /*words*/) {}
    virtual void using_none(const std::string & /*script*/, bool /*success*/) {}
};


class pre_tracer : public null_tracer {
public:
    virtual ~pre_tracer() = default;
    virtual void pre_transform(const std::string & keyword, const stringlist & words) {
        std::cout << join(words) <<  "   :" << keyword << "\n";
    }
};


class string_tracer : public null_tracer {
    std::stringstream trace_;
    std::stringstream script_;
    std::string word_substitutions_;
public:
    virtual ~string_tracer() = default;
    virtual void begin_response(const stringlist & words)
    {
        trace_.str("");
        script_.str("");
        word_substitutions_.clear();
        trace_ << trace_prefix << "input: " << join(words) << '\n';
    }
    virtual void limit(int limit, const std::string & built_in_msg)
    {
        trace_ << trace_prefix << "LIMIT: " << limit << " (" << built_in_msg << ")\n";
    }
    virtual void discard_subclause(const std::string & s)
    {
        trace_ << trace_prefix << "word substitutions made: "
            << (word_substitutions_.empty() ? "<none>" : word_substitutions_)
            << '\n';
        trace_ << trace_prefix << "no transformation keywords found in subclause: " << s << '\n';
        word_substitutions_.clear();
    }
    virtual void word_substitution(const std::string & word, const std::string & substitute)
    {
        if (substitute != word) {
            if (!word_substitutions_.empty())
                word_substitutions_ += ", ";
            word_substitutions_ += word + '/' + substitute;
        }
    }
    virtual void create_memory(const std::string & s) { trace_ << s; }
    virtual void using_memory(const std::string & s)
    {
        trace_
            << trace_prefix << "LIMIT=4 (\"a certain counting mechanism is in a particular state\"),\n"
            << trace_prefix << "  and there are unused memories, so the response is the oldest of these\n";
        script_ << s;
    }
    virtual void subclause_complete(
        const std::string & subclause,
        const stringlist & keystack,
        const rulemap & rules)
    {
        trace_ << trace_prefix << "word substitutions made: "
            << (word_substitutions_.empty() ? "<none>" : word_substitutions_)
            << '\n';
        if (keystack.empty()) {
            if (!subclause.empty())
                trace_ << trace_prefix
                    << "no transformation keywords found in subclause: " << subclause << '\n';
        }
        else {
            trace_ << trace_prefix << "found keywords in subclause: " + subclause + '\n';
            trace_ << trace_prefix << "keyword(precedence) stack:";
            bool comma = false;
            for (auto& keyword : keystack) {
                trace_ << (comma ? ", " : " ") << keyword << "(";
                const auto r = rules.find(keyword);
                if (r != rules.end()) {
                    const auto& rule = r->second;
                    if (rule->has_transformation())
                        trace_ << rule->precedence();
                    else
                        trace_ << "<internal error: no transform associated with this keyword>";
                }
                else
                    trace_ << "<internal error: unknown keyword>";
                trace_ << ')';
                comma = true;
            }
            trace_ << '\n';
        }
    }
    virtual void unknown_key(const std::string & keyword, bool use_nomatch_msg) {
        trace_ << trace_prefix << "ill-formed script: \"" << keyword << "\" is not a keyword\n";
        if (use_nomatch_msg)
            trace_ << trace_prefix << "response is the built-in NOMACH[LIMIT] message\n";
    }
    virtual void decomp_failed(bool use_nomatch_msg) {
        trace_ << trace_prefix << "ill-formed script? No decomposition rule matched input\n";
        if (use_nomatch_msg)
            trace_ << trace_prefix << "response is the built-in NOMACH[LIMIT] message\n";
    }
    virtual void newkey_failed(const std::string & response_source) {
        trace_ << trace_prefix << "keyword stack is empty; response is a " << response_source << " message\n";
    }
    virtual void transformation_limit(size_t limit) {
        trace_ << trace_prefix << "transformation limit reached before response completed (*maxtran " << limit << ")\n";
    }
    virtual void transform(const std::string & t, const std::string & s) {
        trace_ << t;
        script_ << s;
    }
    virtual void memory_stack(const std::string & t) {
        trace_ << t;
    }
    virtual void using_none(const std::string & s, bool success) {
        if (success)
            trace_ << trace_prefix << "response is the next remark from the NONE rule\n";
        else {
            trace_
                << trace_prefix << "response should be the next remark from the NONE rule, but the\n"
                << trace_prefix << "  NONE rule failed - response is the built-in NOMACH[LIMIT] message\n";
        }
        script_ << s;
    }

    std::string text() const { return trace_.str(); }
    std::string script() const { return script_.str(); }
    void clear() { trace_.str(""); script_.str(""); }
};



                //////// //       //// ////////    ///                    
                //       //        //       //    // //                   
                //       //        //      //    //   //                  
///////////     //////   //        //     //    //     //     /////////// 
                //       //        //    //     /////////                 
                //       //        //   //      //     //                 
                //////// //////// //// //////// //     //                 

class eliza {
public:
    eliza(const rulemap & rules, std::shared_ptr<rule_memory> mem_rule)
        : rules_(rules), mem_rule_(mem_rule), tags_(collect_tags(rules_))
    {
        /*  In the 1966 CACM ELIZA paper on page 37 Weizenbaum says
            "the procedure recognizes a comma or a period as a delimiter."
            However, in the MAD-SLIP source code the relevant code is

                W'R WORD .E. $.$ .OR. WORD .E. $,$ .OR. WORD .E. $BUT$

            (W'R means WHENEVER, .E. means equals and alphabetic constants are
            bounded by $-signs.) So BUT is also a delimiter. */
        set_delimeters({ ",", ".", "BUT" });
    }

    ~eliza() = default;

    // true use built-in error msgs (default); false use NONE messages instead
    // (Weizenbaum's ELIZA used built-in error messages. The option to use
    // NONE messages instead is provided for attempts to reproduce conversations
    // with some non-Weizenbaum ELIZAs.)
    void set_use_nomatch_msgs(bool f) { use_nomatch_msgs_ = f; }

    void set_on_newkey_fail_use_none(bool f) { on_newkey_fail_use_none_ = f; }
    //void set_use_limit(bool f) { limit_ = 2; }

    constexpr static size_t default_transformation_limit{ 500 };
    void set_transformation_limit(size_t transformation_limit) { transformation_limit_ = transformation_limit; }
    size_t transformation_limit() const { return transformation_limit_; }

    void set_delimeters(const stringlist & delims)
    {
        delimiters_ = delims;
        punctuation_.clear();
        const std::string bcd_punctuation{"='+.)-$*/,("}; // (excluding space)
        for (const auto & d : delims) {
            if (d.size() == 1) {
                if (std::find(bcd_punctuation.begin(), bcd_punctuation.end(), d[0]) != bcd_punctuation.end())
                    punctuation_ += d[0];
            }
        }
    }

    // provide the user with a window into ELIZA's thought processes(!)
    void set_tracer(tracer * tr) { trace_ = tr; }


    //////////////////////////////// ELIZA ////////////////////////////////
    //
    // produce a response to the given input (this is the core ELIZA algorithm)
    //
    std::string response(const std::string & input)
    {
        // for simplicity, convert the given input string to a list of uppercase words
        // e.g. "Hello, world!" -> ("HELLO" "," "WORLD" ".")
        stringlist words(split_user_input(eliza_uppercase(input), punctuation_));
        trace_->begin_response(words);

        // JW's "a certain counting mechanism" is updated for each response
        limit_ = limit_ % 4 + 1;
        trace_->limit(limit_, nomatch_msgs_[limit_ - 1]);

        // scan for keywords [page 38 (c)]; build the keystack; apply word substitutions
        stringlist keystack;
        int top_rank = 0;
        for (auto word = words.begin(); word != words.end(); ) {
            if (delimiter(*word)) {
                // keep only the first clause to contain a keyword [page 37 (c)]
                if (keystack.empty()) {
                    // discard left of and including, continue scanning what remains
                    ++word;
                    trace_->discard_subclause(join({words.begin(), word}));
                    word = words.erase(words.begin(), word);
                    continue;
                }
                else {
                    // discard right of punctuation, scan is complete
                    word = words.erase(word, words.end());
                    break;
                }
            }

            const auto r = rules_.find(*word);
            if (r != rules_.end()) {
                const auto & rule = r->second;
                if (rule->has_transformation()) {
                    if (rule->precedence() > top_rank) {
                        // *word is a keyword with precedence higher than the highest
                        // keyword found previously: it goes top of the keystack [page 39 (d)]
                        keystack.push_front(*word);
                        top_rank = rule->precedence();
                    }
                    else {
                        // *word is a keyword with precedence lower than the highest
                        // keyword found previously: it goes bottom of the keystack
                        keystack.push_back(*word);
                    }
                }
                const std::string substitute(rule->word_substitute(*word)); // [page 39 (a)]
                trace_->word_substitution(*word, substitute);
                *word = substitute;
            }

            ++word;
        }
        trace_->subclause_complete(join(words), keystack, rules_);

        mem_rule_->clear_trace();
        trace_->memory_stack(mem_rule_->trace_memory_stack());
        if (keystack.empty()) {
            /*  a text without keywords; can we recall a MEMORY ? [page 41 (f)]
                JW's 1966 CACM paper refers to this decision as "a certain counting
                mechanism is in a particular state." The ELIZA code shows that the
                memory is recalled only when LIMIT has the value 4 */
            if ((!use_limit_ or limit_ == 4) and mem_rule_->memory_exists()) {
                trace_->using_memory(mem_rule_->to_string());
                return mem_rule_->recall_memory();
            }
        }

        // the keystack contains all keywords that occur in the given 'input';
        // apply transformation associated with the top keyword [page 39 (d)]
        size_t transformation_count = 0;
        while (!keystack.empty()) {
            const std::string top_keyword = pop_front(keystack);
            trace_->pre_transform(top_keyword, words);

            auto r = rules_.find(top_keyword);
            if (r == rules_.end()) {
                // e.g. could happen if a rule links to a non-existent keyword
                trace_->unknown_key(top_keyword, use_nomatch_msgs_);
                if (use_nomatch_msgs_)
                    return nomatch_msgs_[limit_ - 1];
                break; // (use NONE message)
            }
            auto rule = r->second;

            if (transformation_limit_ and transformation_count++ > transformation_limit_) {
                trace_->transformation_limit(transformation_limit_);
                return "--transformation limit reached (set with *maxtran)--";
            }

            // try to lay down a memory for future use
            mem_rule_->create_memory(top_keyword, words, tags_);
            trace_->create_memory(mem_rule_->trace());

            // perform the transformation for this rule
            std::string link_keyword;
            auto act = rule->apply_transformation(words, tags_, link_keyword);
            trace_->transform(rule->trace(), rule->to_string());

            if (act == rule_base::action::complete)
                return join(words); // decomposition/reassembly successfully applied

            if (act == rule_base::action::inapplicable) {
                // no decomposition rule matched the input words; script error
                trace_->decomp_failed(use_nomatch_msgs_);
                if (use_nomatch_msgs_)
                    return nomatch_msgs_[limit_ - 1];
                break; // (use NONE message)
            }

            assert(act == rule_base::action::linkkey or act == rule_base::action::newkey);

            if (act == rule_base::action::linkkey)
                keystack.push_front(link_keyword); // rule links to another; loop

            // act == rule_base::action::newkey
            else if (keystack.empty()) {
                // newkey means try next highest keyword, but keystack is empty.
                // The 1966 CACM ELIZA paper, page 41, implies in this situation
                // a NONE message is used. The conversations in the Quarton pilot
                // study suggests that a built-in message is used.
                if (!on_newkey_fail_use_none_ and use_nomatch_msgs_) {
                    trace_->newkey_failed("built-in nomatch");
                    return nomatch_msgs_[limit_ - 1];
                }
                trace_->newkey_failed("NONE");
                break; // (use NONE message)
            }

            // try again with the keyword at the top of the stack
        }

        // last resort: the NONE rule never fails to produce a response [page 41 (d)]
        auto none_rule = get_rule<rule_keyword>(rules_, elizalogic::special_rule_none);
        std::string discard;
        const auto act = none_rule->apply_transformation(words, tags_, discard);
        trace_->using_none(none_rule->to_string(), act == rule_base::action::complete);
        if (act == rule_base::action::complete)
            return join(words);
        return nomatch_msgs_[limit_ - 1];
    }
    //////////////////////////////// end ////////////////////////////////


private:
    // JW's "a certain counting mechanism," LIMIT, cycles through 1..4, then back to 1
    int limit_{ 1 };
    bool use_limit_{ true };
    stringlist delimiters_;
    std::string punctuation_;

    // return true iff given s is an ELIZA delimiter
    bool delimiter(const std::string & s) const
    {
        return std::find(delimiters_.begin(), delimiters_.end(), s) != delimiters_.end();
    }

    /*  In the 1966 CACM ELIZA paper on page 41 Weizenbaum says

        "A serious problem which remains to be discussed is the reaction of
        the system in case no keywords remain to serve as transformation
        triggers. This can arise either in case the keystack is empty when
        NEWKEY is invoked or when the input text contained no keywords
        initially.
        "The simplest mechanism supplied is in the form of the special
        reserved keyword "NONE" which must be part of any script."

        However, the McGuire, Lorch, Quarton study conversations show that
        if the keystack is empty when NEWKEY is invoked the response is a
        nomatch message, not a NONE message. */
    bool on_newkey_fail_use_none_{ true };

    // the ELIZA script in 'rulemap' form
    rulemap rules_;

    // the one MEMORY rule
    std::shared_ptr<rule_memory> mem_rule_;

    // e.g. tags[BELIEF] -> (BELIEVE FEEL THINK WISH)
    // (This is derived from rules_. It's a member so we only need derive it once.)
    const tagmap tags_;

    // script error messages hard-coded in JW's ELIZA, selected by LIMIT (our limit_)
    static const char * const nomatch_msgs_[4];
    bool use_nomatch_msgs_{ true };

    // by default ELIZA's thought processes are discarded
    null_tracer nulltr_;
    tracer * trace_{ &nulltr_ };

    // maximum number of transformations applied before giving up
    size_t transformation_limit_{ default_transformation_limit };

    // eliza isn't copyable because various members aren't copyable
    eliza(const eliza &) = delete;
    eliza & operator=(const eliza &) = delete;
};

// script error messages hard-coded in JW's ELIZA, selected by LIMIT (our limit_)
const char * const eliza::nomatch_msgs_[4] = {
    "PLEASE CONTINUE",
    "HMMM",
    "GO ON , PLEASE",
    "I SEE"
};

}//namespace elizalogic





 //////// //       //// ////////    ///     //////   //////  ////////  //// ////////  //////// 
 //       //        //       //    // //   //    // //    // //     //  //  //     //    //    
 //       //        //      //    //   //  //       //       //     //  //  //     //    //    
 //////   //        //     //    //     //  //////  //       ////////   //  ////////     //    
 //       //        //    //     /////////       // //       //   //    //  //           //    
 //       //        //   //      //     // //    // //    // //    //   //  //           //    
 //////// //////// //// //////// //     //  //////   //////  //     // //// //           //    


namespace elizascript { // reader for 1966 ELIZA script file format


/*  This is my understanding of the ELIZA script file from the explanation
    in the CACM article and observation of the example script given in the
    APPENDIX to the CACM article:

    The script is a series of S-expressions. The first S-expression is a list
    of words that ELIZA will emit at startup [page 42 (a)]. This may be
    followed by the atom START. Following that are the pattern-matching and
    message assembly Rules. Finally, there may be an empty list.

    e.g.
        (HOW DO YOU DO.  PLEASE TELL ME YOUR PROBLEM)
        START
        <Rules>
        ()

    The following modified BNF is used to define the ELIZA script syntax.

        x : y ;

    Things on the left of the colon must be replaced by (or "produce") the
    things on the right, and things on the right of the colon are either
    terminals or must also appear on the left in some other rule.
    The semicolon signals the end of the rule. In addition, things on the
    right may be sequences, choices or repetitions:

        x y     means there must be an x followed by a y here
        x|y     means there must be either x or y here
        [x]     means there must be zero or one of x here
        {x}     means there must be zero of more x here; note that {x|y}
                produces, for example, x, y, xx, yy, xy, yx, xyx, xyxxy, ...
        'x'     means literally x, a terminal

    The ELIZA script syntax:

    eliza_script        : opening_remarks ['START'] rules ['(' ')']             ;
    opening_remarks     : '(' {word | punctuation} ')'                          ;
    rules               : keyword_rule {keyword_rule} memory_rule none_rule     ;

    keyword_rule        : '(' keyword rule ')'                                  ;
    keyword             : word                                                  ;
    rule                : '=' substitute_word
                        | 'DLIST' tags
                        | ['=' substitute_word]
                            ['DLIST' tags]
                            [precedence]
                            reference
                        | ['=' substitute_word]
                            ['DLIST' tags]
                            [precedence]
                            transformation {transformation}
                            [reference]                                         ;

    memory_rule         : '(' 'MEMORY' keyword
                            '(' decompose_terms '=' reassemble_terms ')'
                            '(' decompose_terms '=' reassemble_terms ')'
                            '(' decompose_terms '=' reassemble_terms ')'
                            '(' decompose_terms '=' reassemble_terms ')' ')'    ;

    none_rule           : '(' 'NONE' '(' '(' '0' ')'
                            reassemble_pattern {reassemble_pattern} ')' ')'     ;

    substitute_word     : word                                                  ;
    precedence          : integer                                               ;
    reference           : '(' '=' keyword ')'                                   ;

    transformation      : '(' decompose_pattern
                            reassemble_rule {reassemble_rule} ')'               ;
    decompose_pattern   : '(' decompose_terms ')'                               ;
    decompose_terms     : decompose_term {decompose_term}                       ;
    decompose_term      : word | match_count | tags | any_of                    ;
    match_count         : integer                                               ;
    tags                : '(' '/' word {word} ')'                               ;
    any_of              : '(' '*' word {word} ')'                               ;

    reassemble_rule     : reassemble_pattern
                        | reference
                        | newkey
                        | pre_transform_ref                                     ;

    reassemble_pattern  : '(' reassemble_terms ')'                              ;
    reassemble_terms    : reassemble_term {reassemble_term}                     ;
    reassemble_term     : word | punctuation | match_index                      ;
    match_index         : integer                                               ;
    newkey              : '(' 'NEWKEY' ')'                                      ;
    pre_transform_ref   : '(' 'PRE' reassemble_pattern reference ')'            ;

    word                : word_char {word_char}                                 ;
    word_char           : 'A'-'Z' | '-' | ''' (i.e. a single quote)             ;
    punctuation         : ',' | '.'                                             ;
    integer             : digit {digit}                                         ;
    digit               : '0'-'9'                                               ;


    Note that whitespace is ignored, except where it is necessary to separate
    symbols that would otherwise merge. For example, two adjacent words need
    at least one space between them to stop them merging into one.

    To the syntax we must add these semantic rules

    1. No two keyword_rules may have the same keyword.

    2. If there are multiple transformation rules, the decompose_pattern of
    each is tried in turn and the first that successfully matches the user’s
    input text is selected. If none of the decompose_patterns match the user’s
    input, and the transformation rules are not followed by a reference, the
    keyword rule fails to produce a response and ELIZA will emit one of four
    built-in messages.

    3. If a transformation has multiple reassemble_rules they are used in
    turn: the first time a decompose_pattern matches a user's input the first
    reassemble_rule is used to create ELIZA’s response. The next time the
    user's input matches the same decompose_pattern the second reassemble_rule
    is used, and so on. When they have all been used a subsequent match will
    begin again with the first reassemble_rule.

    4. There must be exactly one memory_rule. The keyword associated with the
    memory_rule must also be the keyword in one of the keyword_rules.

    5. There must be a keyword_rule for the special keyword NONE. This rule
    must have a decompose_pattern that matches any text, (0), and associated
    "content-free" remarks, such as "PLEASE GO ON". It must not have a
    substitute_word, precedence or any DLIST tags.

    6. Any tag word referenced in a decompose_pattern must also be associated
    with at least one keyword via the DLIST mechanism.

    7. match_count will match the specified number of words, but doesn't
    specify what the words are. So a match_count of 2 means there must be two
    words here, but they can be any two words. A match_count of 0 means there
    can be any number, including none, of any words here.

    8. match_index is a 1-based index of the parts matching the
    decompose_pattern. For example, a decompose_pattern (A 1 0) will match the
    text "A HILL OF BEANS" and when associated with the reassemble_pattern
    (FIRST 1 SECOND 2 THIRD 3) will produce the output "FIRST A SECOND HILL
    THIRD OF BEANS."

    9. There must exist a keyword_rule for any keyword referred to in a
    (=keyword) reference.

    10. An infinite loop may be created if keyword_rule A has a reference to
    itself or to another keyword_rule, which either refers directly back to A
    or refers back to A via one or more other keyword_rules. In this case
    ELIZA would generate no response message. Weizenbaum does not explicitly
    disallow this. This looping mechanism is fundamental to the possibility
    that ELIZA scripts are Turing complete; looping via the pre_transform_ref
    rule is not necessarily infinite.

    11. The script has the word START following the opening_remarks, and ends
    with an empty list. Both these elements are present in Weizenbaum's
    published DOCTOR script, but he doesn't mention them in the CACM paper.
    The purpose of the START symbol isn't clear, but the ELIZA source code
    appears to use an empty list as a sentinel signalling the end of the
    script. Both elements are included in this formal script syntax as
    optional. 
*/


struct script {
    // ELIZA's opening remarks e.g. "HOW DO YOU DO.  PLEASE TELL ME YOUR PROBLEM"
    stringlist hello_message;

    // maps keywords -> transformation rules
    elizalogic::rulemap rules;

    // the one and only special case MEMORY rule
    std::shared_ptr<elizalogic::rule_memory> mem_rule;
};


struct token {
    // types of token in an ELIZA script file
    enum class typ { eof, symbol, number, open_bracket, close_bracket };

    typ t{ typ::eof };
    std::string value;

    token() = default;
    explicit token(typ t) : t(t) {}
    token(typ t, const std::string & value) : t(t), value(value) {}

    bool symbol()               const { return t == typ::symbol; }
    bool symbol(const char * v) const { return t == typ::symbol and value == v; }
    bool number()               const { return t == typ::number; }
    bool open()                 const { return t == typ::open_bracket; }
    bool close()                const { return t == typ::close_bracket; }
    bool eof()                  const { return t == typ::eof; }

    bool operator==(const token & rhs) const { return t == rhs.t and value == rhs.value; }
};


// this is just good enough to divide the ELIZA script file format
// into tokens useful to eliza_script_reader
template<typename T>
class tokenizer {
public:
    explicit tokenizer(T & script_file) : stream_(script_file) {}

    // return the current token, but don't advance past it
    token peektok()
    {
        if (got_token_)
            return t_;
        got_token_ = true;
        return t_ = readtok();
    }

    // return the current token, advance read point past it
    token nexttok()
    {
        if (got_token_) {
            got_token_ = false;
            return t_;
        }
        return readtok();
    }

    size_t line() const
    {
        return line_number_;
    }

private:
    T & stream_;
    token t_;
    bool got_token_{ false };
    const static size_t buflen_{ 512 };
    uint8_t buf_[buflen_]{ 0 };
    size_t bufdata_{ 0 };
    size_t bufptr_{ 0 };
    size_t line_number_{ 1 };

    token readtok()
    {
        uint8_t ch;
        for (;;) {
            do { // skip whitespace
                if (!nextch(ch))
                    return token(token::typ::eof);
                if (is_newline(ch))
                    consume_newline(ch);
            } while (is_whitespace(ch));
            if (ch != ';')
                break;
            do { // skip comment
                if (!nextch(ch))
                    return token(token::typ::eof);
            } while (!is_newline(ch));
            consume_newline(ch);
        }

        if (ch == '(')
            return token(token::typ::open_bracket);

        if (ch == ')')
            return token(token::typ::close_bracket);

        if (ch == '=')
            return token(token::typ::symbol, "=");

        if (is_digit(ch)) {
            token t(token::typ::number);
            t.value.push_back(ch);
            while (peekch(ch) and is_digit(ch)) {
                t.value.push_back(ch);
                nextch(ch);
            }
            return t;
        }

        // everything else is a symbol
        token t(token::typ::symbol);
        t.value.push_back(ch);
        while (peekch(ch) and !non_symbol(ch) and ch != '=') {
            t.value.push_back(ch);
            nextch(ch);
        }
        t.value = elizalogic::eliza_uppercase(t.value);
        return t;
    }

    bool nextch(uint8_t & ch)
    {
        if (peekch(ch)) {
            ++bufptr_;
            return true;
        }
        return false;
    }

    bool peekch(uint8_t & ch)
    {
        if (bufptr_ == bufdata_) {
            refilbuf();
            if (bufptr_ == bufdata_)
                return false;
        }
        ch = buf_[bufptr_];
        return true;
    }
    
    void refilbuf()
    {
        bufptr_ = bufdata_ = 0;
        if (!stream_.eof()) {
            stream_.read(reinterpret_cast<char *>(buf_), buflen_);
            bufdata_ = static_cast<size_t>(stream_.gcount());
        }
    }

    inline bool is_whitespace(uint8_t ch) const
    {
        return ch <= 0x20 or ch == 0x7F;
        // this must hold: is_newline(ch) implies is_whitespace(ch)
    }

    inline bool is_newline(uint8_t ch) const
    {
        return ch == '\x0A'     // LF
            or ch == '\x0B'     // VT
            or ch == '\x0C'     // FF
            or ch == '\x0D';    // CR
    }

    inline void consume_newline(uint8_t ch)
    {
        if (ch == '\x0D'        // CR
            and peekch(ch)
            and ch == '\x0A')   // LF
            nextch(ch);
        ++line_number_;
    }

    inline bool is_digit(uint8_t ch) const
    {
        return unsigned(ch) - '0' < 10;
    }

    inline bool non_symbol(uint8_t ch) const
    {
        return ch == '(' or ch == ')' or ch == ';' or is_whitespace(ch);
    }
};


template<typename T>
class eliza_script_reader {
public:

    eliza_script_reader(T & script_file, script & s)
        : tok_(script_file), script_(s)
    {
        script_.hello_message = rdlist();
        if (tok_.peektok().symbol("START"))
            tok_.nexttok(); // skip over START, if present

        while (read_rule())
            ;

        // does the script meet the minimum requirements?
        if (script_.rules.find(elizalogic::special_rule_none) == std::end(script_.rules))
            throw std::runtime_error(
                "Script error: no NONE rule specified; see Jan 1966 CACM page 41");
        if (!script_.mem_rule)
            throw std::runtime_error(
                "Script error: no MEMORY rule specified; see Jan 1966 CACM page 41");
        if (script_.rules.find(script_.mem_rule->keyword()) == std::end(script_.rules)) {
            std::string msg("Script error: MEMORY rule keyword '");
            msg += script_.mem_rule->keyword();
            msg += "' is not also a keyword in its own right; see Jan 1966 CACM page 41";
            throw std::runtime_error(msg);
        }
        for (const auto [line_number, referenced_keyword] : occurrences_of_references_) {
            const auto r = script_.rules.find(referenced_keyword);
            if (r == std::end(script_.rules)) {
                std::string msg("Script error on line ");
                msg += std::to_string(line_number);
                msg += ": '=";
                msg += referenced_keyword;
                msg += "' referenced keyword does not exist";
                throw std::runtime_error(msg);
            }
            if (!r->second->has_transformation()) {
                std::string msg("Script error on line ");
                msg += std::to_string(line_number);
                msg += ": '=";
                msg += referenced_keyword;
                msg += "' referenced keyword has no associated transformation rules";
                throw std::runtime_error(msg);
            }
        }
    }

private:
    tokenizer<T> tok_;
    script & script_;

    struct ref {
        size_t line_number;
        std::string referenced_keyword;
        ref(size_t line, const std::string & keyword)
        : line_number(line), referenced_keyword(keyword)
        {}
    };
    std::vector<ref> occurrences_of_references_;


    std::string errormsg(const std::string & msg)
    {
        return std::string("Script error on line ")
            + std::to_string(tok_.line())
            + ": "
            + msg;
    }


    // in the following comments, @ = position in symbol stream on function entry

    // return words between opening and closing brackets
    // if prior is true nexttok() should be the opening bracket, e.g. @(WORD WORD 0 WORD)
    // if prior is false nexttok() should be the first symbol following the
    // opening bracket, e.g. (@WORD WORD 0 WORD)
    stringlist rdlist(bool prior = true)
    {
        stringlist s;
        token t = tok_.nexttok();
        if (prior) {
            if (!t.open())
                throw std::runtime_error(errormsg("expected '('"));
            t = tok_.nexttok();
        }
        while (!t.close()) {
            if (t.symbol())
                s.emplace_back(t.value);
            else if (t.number())
                s.emplace_back(t.value);
            else if (t.open()) {
                // embed entire sublist in one sub-string
                std::string sublist;
                t = tok_.nexttok();
                while (!t.close()) {
                    if (!t.symbol())
                        throw std::runtime_error(errormsg("expected symbol"));
                    if (!sublist.empty())
                        sublist += ' ';
                    sublist += t.value;
                    t = tok_.nexttok();
                }
                s.emplace_back("(" + sublist + ")");
            }
            else
                throw std::runtime_error(errormsg("expected ')'"));
            t = tok_.nexttok();
        }

        return s;
    }


    /* e.g.
        (@MEMORY MY
            (0 YOUR 0 = LETS DISCUSS FURTHER WHY YOUR 3)
            (0 YOUR 0 = EARLIER YOU SAID YOUR 3)
            (0 YOUR 0 = BUT YOUR 3)
            (0 YOUR 0 = DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR 3))
    */
    bool read_memory_rule()
    {
#define MEMFORM "; expected form is (MEMORY keyword (decomp1=reassm1)(decomp2=reassm2)(decomp3=reassm3)(decomp4=reassm4))"

        token t = tok_.nexttok();
        assert(t.symbol("MEMORY"));
        if (script_.mem_rule)
            throw std::runtime_error(errormsg("MEMORY rule already specified"));

        t = tok_.nexttok();
        if (!t.symbol())
            throw std::runtime_error(errormsg("expected keyword to follow MEMORY" MEMFORM));
        script_.mem_rule = std::make_shared<elizalogic::rule_memory>(t.value);

        for (int i = 0; i < elizalogic::rule_memory::num_transformations; ++i) {
            stringlist decomposition;
            std::vector<stringlist> reassembly_rules;

            if (!tok_.nexttok().open())
                throw std::runtime_error(errormsg("expected '('" MEMFORM));
            for (t = tok_.nexttok(); !t.symbol("=") and !t.eof(); t = tok_.nexttok())
                decomposition.push_back(t.value);
            if (decomposition.empty())
                throw std::runtime_error(errormsg("expected 'decompose_terms = reassemble_terms'" MEMFORM));
            if (!t.symbol("="))
                throw std::runtime_error(errormsg("expected '='" MEMFORM));

            stringlist reassembly;
            for (t = tok_.nexttok(); !t.close() and !t.eof(); t = tok_.nexttok())
                reassembly.push_back(t.value);
            if (reassembly.empty())
                throw std::runtime_error(errormsg("expected 'decompose_terms = reassemble_terms'" MEMFORM));
            if (!t.close())
                throw std::runtime_error(errormsg("expected ')'" MEMFORM));
            reassembly_rules.push_back(reassembly);

            std::string index_out_of_range_msg;
            if (!elizalogic::reassembly_indexes_valid(decomposition, reassembly, index_out_of_range_msg))
                throw std::runtime_error(errormsg(index_out_of_range_msg));

            script_.mem_rule->add_transformation_rule(decomposition, reassembly_rules);
        }

        if (!tok_.nexttok().close())
            throw std::runtime_error(errormsg("expected ')'" MEMFORM));

        return true;

#undef MEMFORM
    }


    stringlist read_reassembly()
    {
        if (!tok_.nexttok().open())
            throw std::runtime_error(errormsg("expected '('"));
        if (!tok_.peektok().symbol("PRE")) {
            stringlist reassembly(rdlist(false));
            if (!reassembly.empty() and reassembly[0] == "=") {
                if (reassembly.size() != 2)
                    throw std::runtime_error(errormsg("expected reference keyword to follow '='"));
                occurrences_of_references_.emplace_back(ref(tok_.line(), reassembly[1]));
            }
            return reassembly;
        }

        // It's a PRE reassembly, e.g. (PRE (I ARE 3) (=YOU))
        tok_.nexttok(); // skip "PRE"
        stringlist pre{ "(", "PRE" };
        stringlist reconstruct = rdlist();
        stringlist reference = rdlist();
        if (reference.size() != 2 or reference[0] != "=")
            throw std::runtime_error(errormsg("expected '(=reference)' in PRE rule"));
        occurrences_of_references_.emplace_back(ref(tok_.line(), reference[1]));
        pre.emplace_back("(");
        pre.insert(pre.end(), reconstruct.begin(), reconstruct.end());
        pre.emplace_back(")");
        pre.emplace_back("(");
        pre.insert(pre.end(), reference.begin(), reference.end());
        pre.emplace_back(")");
        pre.emplace_back(")");
        if (!tok_.nexttok().close())
            throw std::runtime_error(errormsg("expected ')'"));
        return pre;
    }

    bool read_keyword_rule()
    {
        std::string keyword, keyword_substitution, msg_keyword;
        int precedence = 0;
        stringlist tags;
        struct transform {
            stringlist decomposition;
            std::vector<stringlist> reassembly;
        };
        std::vector<transform> transformation;
        std::string class_name;

        token t = tok_.nexttok();
        assert(t.symbol());
        keyword = msg_keyword = t.value;
        if (keyword == "NONE")
            keyword = elizalogic::special_rule_none;

        if (script_.rules.find(keyword) != script_.rules.end()) {
            std::string msg("keyword rule already specified for keyword '");
            msg += msg_keyword;
            msg += "'";
            throw std::runtime_error(errormsg(msg));
        }

        if (tok_.peektok().close()) {
            std::string msg("keyword '");
            msg += msg_keyword;
            msg += "' has no associated body";
            throw std::runtime_error(errormsg(msg));
        }

        for (t = tok_.nexttok(); !t.close(); t = tok_.nexttok()) {
            if (t.symbol("=")) {
                t = tok_.nexttok();
                if (!t.symbol())
                    throw std::runtime_error(errormsg("expected keyword"));
                keyword_substitution = t.value;
            }
            else if (t.number())
                precedence = std::stoi(t.value);
            else if (t.symbol("DLIST"))
                tags = rdlist();
            else if (t.open()) {
                // a transformation rule
                t = tok_.peektok();
                if (t.symbol("=")) {
                    // a reference
                    tok_.nexttok();
                    t = tok_.nexttok();
                    if (!t.symbol())
                        throw std::runtime_error(errormsg("expected equivalence class name"));
                    class_name = t.value;
                    occurrences_of_references_.emplace_back(ref(tok_.line(), t.value));

                    if (!tok_.nexttok().close())
                        throw std::runtime_error(errormsg("expected ')'"));
                    if (!tok_.peektok().close())
                        throw std::runtime_error(errormsg("expected ')'"));
                }
                else {
                    // a decompose/reassemble transformation
                    transform trans;
                    trans.decomposition = rdlist();
                    if (trans.decomposition.empty())
                        throw std::runtime_error(errormsg("decompose pattern cannot be empty"));
                    do {
                        trans.reassembly.push_back(read_reassembly());
                        std::string index_out_of_range_msg;
                        if (!elizalogic::reassembly_indexes_valid(trans.decomposition, trans.reassembly.back(), index_out_of_range_msg))
                            throw std::runtime_error(errormsg(index_out_of_range_msg));
                    } while (tok_.peektok().open());
                    if (!tok_.nexttok().close())
                        throw std::runtime_error(errormsg("expected ')'"));
                    transformation.emplace_back(trans);
                }
            }
            else
                throw std::runtime_error(errormsg("malformed rule"));
        }

        auto r = std::make_shared<elizalogic::rule_keyword>(
            keyword, keyword_substitution, precedence, tags, class_name);
        for (auto const & tr : transformation)
            r->add_transformation_rule(tr.decomposition, tr.reassembly);
        script_.rules[keyword] = r;

        return true;
    }

    // read one rule of any type; return false => end of file reached
    bool read_rule()
    {
        token t = tok_.nexttok();
        if (t.eof())
            return false;
        if (!t.open())
            throw std::runtime_error(errormsg("expected '('"));
        t = tok_.peektok();
        if (t.close()) {
            tok_.nexttok();
            return true; // ignore empty rule list, if present
        }
        if (!t.symbol())
            throw std::runtime_error(errormsg("expected keyword|MEMORY|NONE"));
        if (t.value == "MEMORY")
            return read_memory_rule();
        return read_keyword_rule();
    }

};


template<typename T>
void read(T & script_file, script & s)
{
    eliza_script_reader<T> reader(script_file, s);
}

template<>
void read(const char * const & script_text, script & s)
{
    std::stringstream ss(script_text);
    elizascript::read<std::stringstream>(ss, s);
}

template<>
void read(const char * & script_text, script & s)
{
    std::stringstream ss(script_text);
    elizascript::read<std::stringstream>(ss, s);
}


const char * const CACM_1966_01_DOCTOR_script =
    ";\n"
    "; Joseph Weizenbaum's DOCTOR script for ELIZA\n"
    "; Copyright (c) 1966 Association for Computing Machinery, Inc."
    ";\n"
    "; This is a verbatim transcription of the script on page 44 of the\n"
    "; January 1966 edition of Communications of the ACM, with the following\n"
    "; caveats:\n"
    ";\n"
    "; a) Whitespace has been added to help reveal the structure of the script.\n"
    "; b) In the CACM paper six lines were printed twice adjacent to each\n"
    ";    other (with exactly 34 lines between each duplicate), making the\n"
    ";    structure nonsensical. These duplicates have been commented out of\n"
    ";    this transcription.\n"
    "; c) There were no comments in the script in the CACM paper.\n"
    ";\n"
    "\n"
    "\n"
    "(HOW DO YOU DO.  PLEASE TELL ME YOUR PROBLEM)\n"
    "\n"
    "START\n"
    "\n"
    "(SORRY\n"
    "    ((0)\n"
    "        (PLEASE DON'T APOLIGIZE)\n"
    "        (APOLOGIES ARE NOT NECESSARY)\n"
    "        (WHAT FEELINGS DO YOU HAVE WHEN YOU APOLOGIZE)\n"
    "        (I'VE TOLD YOU THAT APOLOGIES ARE NOT REQUIRED)))\n"
    "\n"
    "(DONT = DON'T)\n"
    "(CANT = CAN'T)\n"
    "(WONT = WON'T)\n"
    "\n"
    "(REMEMBER 5\n"
    "    ((0 YOU REMEMBER 0)\n"
    "        (DO YOU OFTEN THINK OF 4)\n"
    "        (DOES THINKING OF 4 BRING ANYTHING ELSE TO MIND)\n"
    "        (WHAT ELSE DO YOU REMEMBER)\n"
    "        (WHY DO YOU REMEMBER 4 JUST NOW)\n"
    "        (WHAT IN THE PRESENT SITUATION REMINDS YOU OF 4)\n"
    "        (WHAT IS THE CONNECTION BETWEEN ME AND 4))\n"
    "    ((0 DO I REMEMBER 0)\n"
    "        (DID YOU THINK I WOULD FORGET 5)\n"
    "        (WHY DO YOU THINK I SHOULD RECALL 5 NOW)\n"
    "        (WHAT ABOUT 5)\n"
    "        (=WHAT)\n"
    "        (YOU MENTIONED 5))\n"
    "    ((0)\n"
    "        (NEWKEY)))\n"
    "\n"
    "(IF 3\n"
    "    ((0 IF 0)\n"
    "        (DO YOU THINK ITS LIKELY THAT 3)\n"
    "        (DO YOU WISH THAT 3)\n"
    "        (WHAT DO YOU THINK ABOUT 3)\n"
    "        (REALLY, 2 3)))\n"
    "; duplicate line removed: (WHAT DO YOU THINK ABOUT 3) (REALLY, 2 3)))\n"
    "\n"
    "(DREAMT 4\n"
    "    ((0 YOU DREAMT 0)\n"
    "        (REALLY, 4)\n"
    "        (HAVE YOU EVER FANTASIED 4 WHILE YOU WERE AWAKE)\n"
    "        (HAVE YOU DREAMT 4 BEFORE)\n"
    "        (=DREAM)\n"
    "        (NEWKEY)))\n"
    "\n"
    "(DREAMED = DREAMT 4\n"
    "    (=DREAMT))\n"
    "\n"
    "(DREAM 3\n"
    "    ((0)\n"
    "        (WHAT DOES THAT DREAM SUGGEST TO YOU)\n"
    "        (DO YOU DREAM OFTEN)\n"
    "        (WHAT PERSONS APPEAR IN YOUR DREAMS)\n"
    "        (DON'T YOU BELIEVE THAT DREAM HAS SOMETHING TO DO WITH YOUR PROBLEM)\n"
    "        (NEWKEY)))\n"
    "\n"
    "(DREAMS = DREAM 3\n"
    "    (=DREAM))\n"
    "\n"
    "(HOW\n"
    "    (=WHAT))\n"
    "(WHEN\n"
    "    (=WHAT))\n"
    "(ALIKE 10\n"
    "    (=DIT))\n"
    "(SAME 10\n"
    "    (=DIT))\n"
    "(CERTAINLY\n"
    "    (=YES))\n"
    "\n"
    "(FEEL DLIST(/BELIEF))\n"
    "(THINK DLIST(/BELIEF))\n"
    "(BELIEVE DLIST(/BELIEF))\n"
    "(WISH DLIST(/BELIEF))\n"
    "\n"
    "(MEMORY MY\n"
    "    (0 YOUR 0 = LETS DISCUSS FURTHER WHY YOUR 3)\n"
    "    (0 YOUR 0 = EARLIER YOU SAID YOUR 3)\n"
    "    (0 YOUR 0 = BUT YOUR 3)\n"
    "    (0 YOUR 0 = DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR 3))\n"
    "\n"
    "(NONE\n"
    "    ((0)\n"
    "        (I AM NOT SURE I UNDERSTAND YOU FULLY)\n"
    "        (PLEASE GO ON)\n"
    "        (WHAT DOES THAT SUGGEST TO YOU)\n"
    "        (DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS)))\n"
    "\n"
    "(PERHAPS\n"
    "    ((0)\n"
    "        (YOU DON'T SEEM QUITE CERTAIN)\n"
    "        (WHY THE UNCERTAIN TONE)\n"
    "        (CAN'T YOU BE MORE POSITIVE)\n"
    "        (YOU AREN'T SURE)\n"
    "        (DON'T YOU KNOW)))\n"
    "\n"
    "(MAYBE\n"
    "    (=PERHAPS))\n"
    "\n"
    "(NAME 15\n"
    "    ((0)\n"
    "        (I AM NOT INTERESTED IN NAMES)\n"
    "        (I'VE TOLD YOU BEFORE, I DON'T CARE ABOUT NAMES - PLEASE CONTINUE)))\n"
    "; duplicate line removed: PLEASE CONTINUE)) )\n"
    "\n"
    "(DEUTSCH\n"
    "    (=XFREMD))\n"
    "(FRANCAIS\n"
    "    (=XFREMD))\n"
    "(ITALIANO\n"
    "    (=XFREMD))\n"
    "(ESPANOL\n"
    "    (=XFREMD))\n"
    "\n"
    "(XFREMD\n"
    "    ((0)\n"
    "        (I AM SORRY, I SPEAK ONLY ENGLISH)))\n"
    "\n"
    "(HELLO\n"
    "    ((0)\n"
    "        (HOW DO YOU DO.  PLEASE STATE YOUR PROBLEM)))\n"
    "\n"
    "(COMPUTER 50\n"
    "    ((0)\n"
    "        (DO COMPUTERS WORRY YOU)\n"
    "        (WHY DO YOU MENTION COMPUTERS)\n"
    "        (WHAT DO YOU THINK MACHINES HAVE TO DO WITH YOUR PROBLEM)\n"
    "        (DON'T YOU THINK COMPUTERS CAN HELP PEOPLE)\n"
    "        (WHAT ABOUT MACHINES WORRIES YOU)\n"
    "        (WHAT DO YOU THINK ABOUT MACHINES)))\n"
    "\n"
    "(MACHINE 50\n"
    "    (=COMPUTER))\n"
    "(MACHINES 50\n"
    "    (=COMPUTER))\n"
    "(COMPUTERS 50\n"
    "    (=COMPUTER))\n"
    "\n"
    "(AM = ARE\n"
    "    ((0 ARE YOU 0)\n"
    "        (DO YOU BELIEVE YOU ARE 4)\n"
    "        (WOULD YOU WANT TO BE 4)\n"
    "        (YOU WISH I WOULD TELL YOU YOU ARE 4)\n"
    "        (WHAT WOULD IT MEAN IF YOU WERE 4)\n"
    "        (=WHAT))\n"
    "    ((0)\n"
    "        (WHY DO YOU SAY 'AM')\n"
    "        (I DON'T UNDERSTAND THAT)))\n"
    "\n"
    "(ARE\n"
    "    ((0 ARE I 0)\n"
    "        (WHY ARE YOU INTERESTED IN WHETHER I AM 4 OR NOT)\n"
    "        (WOULD YOU PREFER IF I WEREN'T 4)\n"
    "        (PERHAPS I AM 4 IN YOUR FANTASIES)\n"
    "        (DO YOU SOMETIMES THINK I AM 4)\n"
    "        (=WHAT))\n"
    "    ((0 ARE 0)\n"
    "        (DID YOU THINK THEY MIGHT NOT BE 3)\n"
    "        (WOULD YOU LIKE IT IF THEY WERE NOT 3)\n"
    "        (WHAT IF THEY WERE NOT 3)\n"
    "        (POSSIBLY THEY ARE 3)))\n"
    "\n"
    "(YOUR = MY\n"
    "    ((0 MY 0)\n"
    "        (WHY ARE YOU CONCERNED OVER MY 3)\n"
    "        (WHAT ABOUT YOUR OWN 3)\n"
    "        (ARE YOU WORRIED ABOUT SOMEONE ELSES 3)\n"
    "        (REALLY, MY 3)))\n"
    "\n"
    "(WAS 2\n"
    "    ((0 WAS YOU 0)\n"
    "        (WHAT IF YOU WERE 4)\n"
    "        (DO YOU THINK YOU WERE 4)\n"
    "        (WERE YOU 4)\n"
    "        (WHAT WOULD IT MEAN IF YOU WERE 4)\n"
    "        (WHAT DOES ' 4 ' SUGGEST TO YOU)\n"
    "        (=WHAT))\n"
    "    ((0 YOU WAS 0)\n"
    "        (WERE YOU REALLY)\n"
    "        (WHY DO YOU TELL ME YOU WERE 4 NOW)\n"
    "; duplicate line removed: (WERE YOU REALLY) (WHY DO YOU TELL ME YOU WERE 4 NOW)\n"
    "        (PERHAPS I ALREADY KNEW YOU WERE 4))\n"
    "    ((0 WAS I 0)\n"
    "        (WOULD YOU LIKE TO BELIEVE I WAS 4)\n"
    "        (WHAT SUGGESTS THAT I WAS 4)\n"
    "        (WHAT DO YOU THINK)\n"
    "        (PERHAPS I WAS 4)\n"
    "        (WHAT IF I HAD BEEN 4))\n"
    "    ((0)\n"
    "        (NEWKEY)))\n"
    "\n"
    "(WERE = WAS\n"
    "    (=WAS))\n"
    "(ME = YOU)\n"
    "\n"
    "(YOU'RE = I'M\n"
    "    ((0 I'M 0)\n"
    "        (PRE (I ARE 3) (=YOU))))\n"
    "\n"
    "(I'M = YOU'RE\n"
    "    ((0 YOU'RE 0)\n"
    "        (PRE (YOU ARE 3) (=I))))\n"
    "\n"
    "(MYSELF = YOURSELF)\n"
    "(YOURSELF = MYSELF)\n"
    "\n"
    "(MOTHER DLIST(/NOUN FAMILY))\n"
    "(MOM = MOTHER DLIST(/ FAMILY))\n"
    "(DAD = FATHER DLIST(/ FAMILY))\n"
    "(FATHER DLIST(/NOUN FAMILY))\n"
    "(SISTER DLIST(/FAMILY))\n"
    "(BROTHER DLIST(/FAMILY))\n"
    "(WIFE DLIST(/FAMILY))\n"
    "(CHILDREN DLIST(/FAMILY))\n"
    "\n"
    "(I = YOU\n"
    "    ((0 YOU (* WANT NEED) 0)\n"
    "        (WHAT WOULD IT MEAN TO YOU IF YOU GOT 4)\n"
    "        (WHY DO YOU WANT 4)\n"
    "        (SUPPOSE YOU GOT 4 SOON)\n"
    "        (WHAT IF YOU NEVER GOT 4)\n"
    "        (WHAT WOULD GETTING 4 MEAN TO YOU)\n"
    "        (WHAT DOES WANTING 4 HAVE TO DO WITH THIS DISCUSSION))\n"
    "    ((0 YOU ARE 0 (*SAD UNHAPPY DEPRESSED SICK ) 0)\n"
    "        (I AM SORRY TO HEAR YOU ARE 5)\n"
    "        (DO YOU THINK COMING HERE WILL HELP YOU NOT TO BE 5)\n"
    "        (I'M SURE ITS NOT PLEASANT TO BE 5)\n"
    "        (CAN YOU EXPLAIN WHAT MADE YOU 5))\n"
    "    ((0 YOU ARE 0 (*HAPPY ELATED GLAD BETTER) 0)\n"
    "        (HOW HAVE I HELPED YOU TO BE 5)\n"
    "        (HAS YOUR TREATMENT MADE YOU 5)\n"
    "        (WHAT MAKES YOU 5 JUST NOW)\n"
    "        (CAN YOU EXPLAIN WHY YOU ARE SUDDENLY 5))\n"
    "    ((0 YOU WAS 0)\n"
    "        (=WAS))\n"
    "; duplicate line removed: ((0 YOU WAS 0) (=WAS))\n"
    "    ((0 YOU (/BELIEF) YOU 0)\n"
    "        (DO YOU REALLY THINK SO)\n"
    "        (BUT YOU ARE NOT SURE YOU 5)\n"
    "        (DO YOU REALLY DOUBT YOU 5))\n"
    "    ((0 YOU 0 (/BELIEF) 0 I 0)\n"
    "        (=YOU))\n"
    "    ((0 YOU ARE 0)\n"
    "        (IS IT BECAUSE YOU ARE 4 THAT YOU CAME TO ME)\n"
    "        (HOW LONG HAVE YOU BEEN 4)\n"
    "        (DO YOU BELIEVE IT NORMAL TO BE 4)\n"
    "        (DO YOU ENJOY BEING 4))\n"
    "    ((0 YOU (* CAN'T CANNOT) 0)\n"
    "        (HOW DO YOU KNOW YOU CAN'T 4)\n"
    "        (HAVE YOU TRIED)\n"
    "        (PERHAPS YOU COULD 4 NOW)\n"
    "        (DO YOU REALLY WANT TO BE ABLE TO 4))\n"
    "    ((0 YOU DON'T 0)\n"
    "        (DON'T YOU REALLY 4)\n"
    "        (WHY DON'T YOU 4)\n"
    "        (DO YOU WISH TO BE ABLE TO 4)\n"
    "        (DOES THAT TROUBLE YOU))\n"
    "    ((0 YOU FEEL 0)\n"
    "        (TELL ME MORE ABOUT SUCH FEELINGS)\n"
    "        (DO YOU OFTEN FEEL 4)\n"
    "        (DO YOU ENJOY FEELING 4)\n"
    "        (OF WHAT DOES FEELING 4 REMIND YOU))\n"
    "    ((0 YOU 0 I 0)\n"
    "        (PERHAPS IN YOUR FANTASY WE 3 EACH OTHER)\n"
    "        (DO YOU WISH TO 3 ME)\n"
    "        (YOU SEEM TO NEED TO 3 ME)\n"
    "        (DO YOU 3 ANYONE ELSE))\n"
    "    ((0)\n"
    "        (YOU SAY 1)\n"
    "        (CAN YOU ELABORATE ON THAT)\n"
    "        (DO YOU SAY 1 FOR SOME SPECIAL REASON)\n"
    "        (THAT'S QUITE INTERESTING)))\n"
    "\n"
    "(YOU = I\n"
    "    ((0 I REMIND YOU OF 0)\n"
    "        (=DIT))\n"
    "    ((0 I ARE 0)\n"
    "        (WHAT MAKES YOU THINK I AM 4)\n"
    "        (DOES IT PLEASE YOU TO BELIEVE I AM 4)\n"
    "        (DO YOU SOMETIMES WISH YOU WERE 4)\n"
    "        (PERHAPS YOU WOULD LIKE TO BE 4))\n"
    "    ((0 I 0 YOU)\n"
    "        (WHY DO YOU THINK I 3 YOU)\n"
    "        (YOU LIKE TO THINK I 3 YOU - DON'T YOU)\n"
    "        (WHAT MAKES YOU THINK I 3 YOU)\n"
    "        (REALLY, I 3 YOU)\n"
    "        (DO YOU WISH TO BELIEVE I 3 YOU)\n"
    "; duplicate line removed: (REALLY, I 3 YOU) (DO YOU WISH TO BELIEVE I 3 YOU)\n"
    "        (SUPPOSE I DID 3 YOU - WHAT WOULD THAT MEAN)\n"
    "        (DOES SOMEONE ELSE BELIEVE I 3 YOU))\n"
    "    ((0 I 0)\n"
    "        (WE WERE DISCUSSING YOU - NOT ME)\n"
    "        (OH, I 3)\n"
    "        (YOU'RE NOT REALLY TALKING ABOUT ME - ARE YOU)\n"
    "        (WHAT ARE YOUR FEELINGS NOW)))\n"
    "\n"
    "(YES\n"
    "    ((0)\n"
    "        (YOU SEEM QUITE POSITIVE)\n"
    "        (YOU ARE SURE)\n"
    "        (I SEE)\n"
    "        (I UNDERSTAND)))\n"
    "\n"
    "(NO\n"
    "    ((0)\n"
    "        (ARE YOU SAYING 'NO' JUST TO BE NEGATIVE)\n"
    "        (YOU ARE BEING A BIT NEGATIVE)\n"
    "        (WHY NOT)\n"
    "        (WHY 'NO')))\n"
    "\n"
    "(MY = YOUR 2\n"
    "    ((0 YOUR 0 (/FAMILY) 0)\n"
    "        (TELL ME MORE ABOUT YOUR FAMILY)\n"
    "        (WHO ELSE IN YOUR FAMILY 5)\n"
    "        (YOUR 4)\n"
    "        (WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR 4))\n"
    "    ((0 YOUR 0)\n"
    "        (YOUR 3)\n"
    "        (WHY DO YOU SAY YOUR 3)\n"
    "        (DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU)\n"
    "        (IS IT IMPORTANT TO YOU THAT 2 3)))\n"
    "\n"
    "(CAN\n"
    "    ((0 CAN I 0)\n"
    "        (YOU BELIEVE I CAN 4 DON'T YOU)\n"
    "        (=WHAT)\n"
    "        (YOU WANT ME TO BE ABLE TO 4)\n"
    "        (PERHAPS YOU WOULD LIKE TO BE ABLE TO 4 YOURSELF))\n"
    "    ((0 CAN YOU 0)\n"
    "        (WHETHER OR NOT YOU CAN 4 DEPENDS ON YOU MORE THAN ON ME)\n"
    "        (DO YOU WANT TO BE ABLE TO 4)\n"
    "        (PERHAPS YOU DON'T WANT TO 4)\n"
    "        (=WHAT)))\n"
    "\n"
    "(WHAT\n"
    "    ((0)\n"
    "        (WHY DO YOU ASK)\n"
    "        (DOES THAT QUESTION INTEREST YOU)\n"
    "        (WHAT IS IT YOU REALLY WANT TO KNOW)\n"
    "        (ARE SUCH QUESTIONS MUCH ON YOUR MIND)\n"
    "        (WHAT ANSWER WOULD PLEASE YOU MOST)\n"
    "        (WHAT DO YOU THINK)\n"
    "        (WHAT COMES TO YOUR MIND WHEN YOU ASK THAT)\n"
    "        (HAVE YOU ASKED SUCH QUESTIONS BEFORE)\n"
    "        (HAVE YOU ASKED ANYONE ELSE)))\n"
    "\n"
    "(BECAUSE\n"
    "    ((0)\n"
    "        (IS THAT THE REAL REASON)\n"
    "        (DON'T ANY OTHER REASONS COME TO MIND)\n"
    "        (DOES THAT REASON SEEM TO EXPLAIN ANYTHING ELSE)\n"
    "        (WHAT OTHER REASONS MIGHT THERE BE)))\n"
    "\n"
    "(WHY\n"
    "    ((0 WHY DON'T I 0)\n"
    "        (DO YOU BELIEVE I DON'T 5)\n"
    "        (PERHAPS I WILL 5 IN GOOD TIME)\n"
    "        (SHOULD YOU 5 YOURSELF)\n"
    "        (YOU WANT ME TO 5)\n"
    "        (=WHAT))\n"
    "; duplicate line removed: (=WHAT))\n"
    "    ((0 WHY CAN'T YOU 0)\n"
    "        (DO YOU THINK YOU SHOULD BE ABLE TO 5)\n"
    "        (DO YOU WANT TO BE ABLE TO 5)\n"
    "        (DO YOU BELIEVE THIS WILL HELP YOU TO 5)\n"
    "        (HAVE YOU ANY IDEA WHY YOU CAN'T 5)\n"
    "        (=WHAT))\n"
    "    (=WHAT))\n"
    "\n"
    "(EVERYONE 2\n"
    "    ((0 (* EVERYONE EVERYBODY NOBODY NOONE) 0)\n"
    "        (REALLY, 2)\n"
    "        (SURELY NOT 2)\n"
    "        (CAN YOU THINK OF ANYONE IN PARTICULAR)\n"
    "        (WHO, FOR EXAMPLE)\n"
    "        (YOU ARE THINKING OF A VERY SPECIAL PERSON)\n"
    "        (WHO, MAY I ASK)\n"
    "        (SOMEONE SPECIAL PERHAPS)\n"
    "        (YOU HAVE A PARTICULAR PERSON IN MIND, DON'T YOU)\n"
    "        (WHO DO YOU THINK YOU'RE TALKING ABOUT)))\n"
    "\n"
    "(EVERYBODY 2\n"
    "    (= EVERYONE))\n"
    "(NOBODY 2\n"
    "    (= EVERYONE))\n"
    "(NOONE 2\n"
    "    (= EVERYONE))\n"
    "\n"
    "(ALWAYS 1\n"
    "    ((0)\n"
    "        (CAN YOU THINK OF A SPECIFIC EXAMPLE)\n"
    "        (WHEN)\n"
    "        (WHAT INCIDENT ARE YOU THINKING OF)\n"
    "        (REALLY, ALWAYS)))\n"
    "\n"
    "(LIKE 10\n"
    "    ((0 (*AM IS ARE WAS) 0 LIKE 0)\n"
    "        (=DIT))\n"
    "    ((0)\n"
    "        (NEWKEY)))\n"
    "\n"
    "(DIT\n"
    "    ((0)\n"
    "        (IN WHAT WAY)\n"
    "        (WHAT RESEMBLANCE DO YOU SEE)\n"
    "        (WHAT DOES THAT SIMILARITY SUGGEST TO YOU)\n"
    "        (WHAT OTHER CONNECTIONS DO YOU SEE)\n"
    "        (WHAT DO YOU SUPPOSE THAT RESEMBLANCE MEANS)\n"
    "        (WHAT IS THE CONNECTION, DO YOU SUPPOSE)\n"
    "        (COULD THERE REALLY BE SOME CONNECTION)\n"
    "        (HOW)))\n"
    "\n"
    "()\n"
    "\n"
    "; --- End of ELIZA script ---\n"
    "\n"
    "\n"
    "; The ELIZA script syntax:\n"
    ";\n"
    "; eliza_script        : opening_remarks ['START'] rules ['(' ')']             ;\n"
    "; opening_remarks     : '(' {word | punctuation} ')'                          ;\n"
    "; rules               : keyword_rule {keyword_rule} memory_rule none_rule     ;\n"
    ";\n"
    "; keyword_rule        : '(' keyword rule ')'                                  ;\n"
    "; keyword             : word                                                  ;\n"
    "; rule                : '=' substitute_word\n"
    ";                     | 'DLIST' tags\n"
    ";                     | ['=' substitute_word]\n"
    ";                         ['DLIST' tags]\n"
    ";                         [precedence]\n"
    ";                         reference\n"
    ";                     | ['=' substitute_word]\n"
    ";                         ['DLIST' tags]\n"
    ";                         [precedence]\n"
    ";                         transformation {transformation}\n"
    ";                         [reference]                                         ;\n"
    ";\n"
    "; memory_rule         : '(' 'MEMORY' keyword\n"
    ";                         '(' decompose_terms '=' reassemble_terms ')'\n"
    ";                         '(' decompose_terms '=' reassemble_terms ')'\n"
    ";                         '(' decompose_terms '=' reassemble_terms ')'\n"
    ";                         '(' decompose_terms '=' reassemble_terms ')' ')'    ;\n"
    ";\n"
    "; none_rule           : '(' 'NONE' '(' '(' '0' ')'\n"
    ";                         reassemble_pattern {reassemble_pattern} ')' ')'     ;\n"
    ";\n"
    "; substitute_word     : word                                                  ;\n"
    "; precedence          : integer                                               ;\n"
    "; reference           : '(' '=' keyword ')'                                   ;\n"
    ";\n"
    "; transformation      : '(' decompose_pattern\n"
    ";                         reassemble_rule {reassemble_rule} ')'               ;\n"
    "; decompose_pattern   : '(' decompose_terms ')'                               ;\n"
    "; decompose_terms     : decompose_term {decompose_term}                       ;\n"
    "; decompose_term      : word | match_count | tags | any_of                    ;\n"
    "; match_count         : integer                                               ;\n"
    "; tags                : '(' '/' word {word} ')'                               ;\n"
    "; any_of              : '(' '*' word {word} ')'                               ;\n"
    ";\n"
    "; reassemble_rule     : reassemble_pattern\n"
    ";                     | reference\n"
    ";                     | newkey\n"
    ";                     | pre_transform_ref                                     ;\n"
    ";\n"
    "; reassemble_pattern  : '(' reassemble_terms ')'                              ;\n"
    "; reassemble_terms    : reassemble_term {reassemble_term}                     ;\n"
    "; reassemble_term     : word | punctuation | match_index                      ;\n"
    "; match_index         : integer                                               ;\n"
    "; newkey              : '(' 'NEWKEY' ')'                                      ;\n"
    "; pre_transform_ref   : '(' 'PRE' reassemble_pattern reference ')'            ;\n"
    ";\n"
    "; word                : word_char {word_char}                                 ;\n"
    "; word_char           : 'A'-'Z' | '-' | ''' (i.e. a single quote)             ;\n"
    "; punctuation         : ',' | '.'                                             ;\n"
    "; integer             : digit {digit}                                         ;\n"
    "; digit               : '0'-'9'                                               ;\n"
    "\n"
    "\n"
    "; (See https://github.com/anthay/ELIZA for details of this implementation.)\n"
    "\n";


}//namespace elizascript



 //////// //       //// ////////    ///    //////// ////////  //////  //////// 
 //       //        //       //    // //      //    //       //    //    //    
 //       //        //      //    //   //     //    //       //          //    
 //////   //        //     //    //     //    //    //////    //////     //    
 //       //        //    //     /////////    //    //             //    //    
 //       //        //   //      //     //    //    //       //    //    //    
 //////// //////// //// //////// //     //    //    ////////  //////     //    

namespace elizatest { // basic test of whether this simulation is accurate



struct exchange {
    const char * prompt;    // input to ELIZA
    const char * response;  // output expected from ELIZA
};

const exchange weizenbaum_1966_cacm_conversation[] = {

    // --- exact conversation quoted in Weizenbaum's 1966 CACM article ---

    { "Men are all alike.",
      "IN WHAT WAY" },

    { "They're always bugging us about something or other.",
      "CAN YOU THINK OF A SPECIFIC EXAMPLE" },

    { "Well, my boyfriend made me come here.",
      "YOUR BOYFRIEND MADE YOU COME HERE" },

    { "He says I'm depressed much of the time.",
      "I AM SORRY TO HEAR YOU ARE DEPRESSED" },

    { "It's true. I am unhappy.",
      "DO YOU THINK COMING HERE WILL HELP YOU NOT TO BE UNHAPPY" },

    { "I need some help, that much seems certain.",
      "WHAT WOULD IT MEAN TO YOU IF YOU GOT SOME HELP" },

    { "Perhaps I could learn to get along with my mother.",
      "TELL ME MORE ABOUT YOUR FAMILY" },

    { "My mother takes care of me.",
      "WHO ELSE IN YOUR FAMILY TAKES CARE OF YOU" },

    { "My father.",
      "YOUR FATHER" },

    { "You are like my father in some ways.",
      "WHAT RESEMBLANCE DO YOU SEE" },

    // In the CACM article, the following prompt contained no comma.
    // Without the comma, this simulation responds "WHAT MAKES YOU
    // THINK I AM NOT VERY AGGRESSIVE BUT YOU THINK I DON'T WANT YOU TO
    // NOTICE THAT". I assume the comma got lost from the CACM article.
    //{ "You are not very aggressive, but I think you don't want me to notice that.",
    //
    // UPDATE: We now have a version of Weizenbaum's original MAD-SLIP
    // source code where we see that the word "BUT" is also considered
    // to be a delimiter. So I was wrong to assume a missing comma.
    { "You are not very aggressive but I think you don't want me to notice that.",
      "WHAT MAKES YOU THINK I AM NOT VERY AGGRESSIVE" },

    { "You don't argue with me.",
      "WHY DO YOU THINK I DON'T ARGUE WITH YOU" },

    { "You are afraid of me.",
      "DOES IT PLEASE YOU TO BELIEVE I AM AFRAID OF YOU" },

    { "My father is afraid of everybody.",
      "WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR FATHER" },

    { "Bullies.",
      "DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR BOYFRIEND MADE YOU COME HERE" },

    // --- end of 1966 CACM article conversation ---
};
const int weizenbaum_1966_cacm_conversation_size = std::size(weizenbaum_1966_cacm_conversation);




// return a string in ELIZA script format representing given script s
std::string to_string(const elizascript::script & s)
{
    std::string result;
    result += "(" + join(s.hello_message) + ")\n";
    for (const auto & r : s.rules)
        result += r.second->to_string();
    result += s.mem_rule->to_string();
    return result;
}


DEF_TEST_FUNC(script_test)
{
    /* Test combinations of keyword_rule

    keyword_rule : '(' keyword rule ')' ;
    keyword      : word ;
    rule         : '=' substitute_word
                 | 'DLIST' tags
                 | ['=' substitute_word]
                     ['DLIST' tags]
                     [precedence]
                     reference
                 | ['=' substitute_word]
                     ['DLIST' tags]
                     [precedence]
                     transformation {transformation}
                     [reference] ;
    */

    const char * script_text =
        "(OPENING REMARKS)\n"

        "(K00 = SUBSTITUTEWORD)\n"

        "(K01 DLIST(/TAG1 TAG2))\n"

        "(K10\n"
        "    (=REFERENCE))\n"
        "(K11 99\n"
        "    (=REFERENCE))\n"
        "(K12 DLIST(/TAG1 TAG2)\n"
        "    (=REFERENCE))\n"
        "(K13= SUBSTITUTEWORD\n"
        "    (=REFERENCE))\n"
        "(K14 DLIST(/TAG1 TAG2) 99\n"
        "    (=REFERENCE))\n"
        "(K15 =SUBSTITUTEWORD 99\n"
        "    (=REFERENCE))\n"
        "(K16=SUBSTITUTEWORD DLIST(/TAG1 TAG2)\n"
        "    (=REFERENCE))\n"
        "(K17 = SUBSTITUTEWORD DLIST(/TAG1 TAG2) 99\n"
        "    (=REFERENCE))\n"

        "(K20\n"
        "    ((DECOMPOSE (/TAG1 TAG2) PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K21 99\n"
        "    ((DECOMPOSE (*GOOD BAD UGLY) PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K22 DLIST(/TAG1 TAG2)\n"
        "    ((DECOMPOSE (*GOOD BAD) (/TAG2 TAG3) PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K23 = SUBSTITUTEWORD\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K24 DLIST(/TAG1 TAG2) 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K25 = SUBSTITUTEWORD 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K26 = SUBSTITUTEWORD DLIST(/TAG1)\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K27 = SUBSTITUTEWORD DLIST(/TAG1 TAG2) 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (PRE (REASSEMBLE RULE) (=K26))))\n"

        "(K30\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (= REFERENCE))\n"
        "(K31 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K32 DLIST(/TAG1 TAG2 TAG3)\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K33 = SUBSTITUTEWORD\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K34 DLIST(/TAG1 TAG2) 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K35 = SUBSTITUTEWORD 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K36 = SUBSTITUTEWORD DLIST(/TAG1 TAG2)\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K37 = SUBSTITUTEWORD DLIST(/TAG1 TAG2) 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K38 = SUBSTITUTEWORD DLIST(/TAG1 TAG2) 99\n"
        "    ((DECOMPOSE PATTERN 1)\n"
        "        (REASSEMBLE RULE A1)\n"
        "        (REASSEMBLE RULE B1)\n"
        "        (REASSEMBLE RULE C1))\n"
        "    ((DECOMPOSE PATTERN 2)\n"
        "        (REASSEMBLE RULE A2)\n"
        "        (REASSEMBLE RULE B2)\n"
        "        (REASSEMBLE RULE C2)\n"
        "        (REASSEMBLE RULE D2))\n"
        "    (=REFERENCE))\n"

        "(REFERENCE\n"
        "    ((0)\n"
        "        (REFERENCE)))\n"

        "(NONE\n"
        "    ((0)\n"
        "        (ANY NUMBER OF, BUT AT LEAST ONE, CONTEXT-FREE MESSAGES)\n"
        "        (I SEE)\n"
        "        (PLEASE GO ON)))\n"

        "(MEMORY K10\n"
        "    (0 = A)\n"
        "    (0 = B)\n"
        "    (0 = C)\n"
        "    (0 = D))\n";

    const char * recreated_script_text =
        "(OPENING REMARKS)\n"

        "(K00 = SUBSTITUTEWORD)\n"

        "(K01 DLIST(/TAG1 TAG2))\n"

        "(K10\n"
        "    (=REFERENCE))\n"
        "(K11 99\n"
        "    (=REFERENCE))\n"
        "(K12 DLIST(/TAG1 TAG2)\n"
        "    (=REFERENCE))\n"
        "(K13 = SUBSTITUTEWORD\n"
        "    (=REFERENCE))\n"
        "(K14 DLIST(/TAG1 TAG2) 99\n"
        "    (=REFERENCE))\n"
        "(K15 = SUBSTITUTEWORD 99\n"
        "    (=REFERENCE))\n"
        "(K16 = SUBSTITUTEWORD DLIST(/TAG1 TAG2)\n"
        "    (=REFERENCE))\n"
        "(K17 = SUBSTITUTEWORD DLIST(/TAG1 TAG2) 99\n"
        "    (=REFERENCE))\n"

        "(K20\n"
        "    ((DECOMPOSE (/TAG1 TAG2) PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K21 99\n"
        "    ((DECOMPOSE (*GOOD BAD UGLY) PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K22 DLIST(/TAG1 TAG2)\n"
        "    ((DECOMPOSE (*GOOD BAD) (/TAG2 TAG3) PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K23 = SUBSTITUTEWORD\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K24 DLIST(/TAG1 TAG2) 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K25 = SUBSTITUTEWORD 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K26 = SUBSTITUTEWORD DLIST(/TAG1)\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE)))\n"
        "(K27 = SUBSTITUTEWORD DLIST(/TAG1 TAG2) 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        ( PRE ( REASSEMBLE RULE ) ( = K26 ) )))\n"

        "(K30\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K31 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K32 DLIST(/TAG1 TAG2 TAG3)\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K33 = SUBSTITUTEWORD\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K34 DLIST(/TAG1 TAG2) 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K35 = SUBSTITUTEWORD 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K36 = SUBSTITUTEWORD DLIST(/TAG1 TAG2)\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K37 = SUBSTITUTEWORD DLIST(/TAG1 TAG2) 99\n"
        "    ((DECOMPOSE PATTERN)\n"
        "        (REASSEMBLE RULE))\n"
        "    (=REFERENCE))\n"
        "(K38 = SUBSTITUTEWORD DLIST(/TAG1 TAG2) 99\n"
        "    ((DECOMPOSE PATTERN 1)\n"
        "        (REASSEMBLE RULE A1)\n"
        "        (REASSEMBLE RULE B1)\n"
        "        (REASSEMBLE RULE C1))\n"
        "    ((DECOMPOSE PATTERN 2)\n"
        "        (REASSEMBLE RULE A2)\n"
        "        (REASSEMBLE RULE B2)\n"
        "        (REASSEMBLE RULE C2)\n"
        "        (REASSEMBLE RULE D2))\n"
        "    (=REFERENCE))\n"

        "(REFERENCE\n"
        "    ((0)\n"
        "        (REFERENCE)))\n"

        "(NONE\n"
        "    ((0)\n"
        "        (ANY NUMBER OF, BUT AT LEAST ONE, CONTEXT-FREE MESSAGES)\n"
        "        (I SEE)\n"
        "        (PLEASE GO ON)))\n"

        "(MEMORY K10\n"
        "    (0 = A)\n"
        "    (0 = B)\n"
        "    (0 = C)\n"
        "    (0 = D))\n";


    elizascript::script s;
    elizascript::read(script_text, s);

    TEST_EQUAL(s.rules.size(), (size_t)29);
    TEST_EQUAL(to_string(s), recreated_script_text);
    const elizalogic::tagmap tags(elizalogic::collect_tags(s.rules));
    TEST_EQUAL(tags.size(), (size_t)3);
    TEST_EQUAL(join(tags.at("TAG1")), "K01 K12 K14 K16 K17 K22 K24 K26 K27 K32 K34 K36 K37 K38");
    TEST_EQUAL(join(tags.at("TAG2")), "K01 K12 K14 K16 K17 K22 K24 K27 K32 K34 K36 K37 K38");
    TEST_EQUAL(join(tags.at("TAG3")), "K32");


    auto read_script = [](const std::string & script_text) -> std::string {
        try {
            elizascript::script s;
            std::stringstream ss(script_text);
            elizascript::read<std::stringstream>(ss, s);
            return "success";
        }
        catch (const std::exception & e) {
            return e.what();
        }
    };

    std::string status = read_script("");
    TEST_EQUAL(status, "Script error on line 1: expected '('");
    status = read_script("(");
    TEST_EQUAL(status, "Script error on line 1: expected ')'");
    status = read_script("()");
    TEST_EQUAL(status, "Script error: no NONE rule specified; see Jan 1966 CACM page 41");
    status = read_script("()\n(");
    TEST_EQUAL(status, "Script error on line 2: expected keyword|MEMORY|NONE");
    status = read_script("()\n(NONE");
    TEST_EQUAL(status, "Script error on line 2: malformed rule");
    status = read_script("()\n(NONE\n(");
    TEST_EQUAL(status, "Script error on line 3: expected '('");
    status = read_script("()\n(NONE\n((");
    TEST_EQUAL(status, "Script error on line 3: expected ')'");
    status = read_script("()\n(NONE\n(())");
    TEST_EQUAL(status, "Script error on line 3: decompose pattern cannot be empty");
    status = read_script("()\n(NONE\n((0)()");
    TEST_EQUAL(status, "Script error on line 3: expected ')'");
    status = read_script("()\n(NONE\n((0)()");
    TEST_EQUAL(status, "Script error on line 3: expected ')'");
    status = read_script("()\n(NONE\n((0)())");
    TEST_EQUAL(status, "Script error on line 3: malformed rule");
    status = read_script("()\n(NONE\n((0)()))");
    TEST_EQUAL(status, "Script error: no MEMORY rule specified; see Jan 1966 CACM page 41");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY");
    TEST_EQUAL(status, "Script error on line 4: expected keyword to follow MEMORY; expected form is (MEMORY keyword (decomp1=reassm1)(decomp2=reassm2)(decomp3=reassm3)(decomp4=reassm4))");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY");
    TEST_EQUAL(status, "Script error on line 4: expected '('; expected form is (MEMORY keyword (decomp1=reassm1)(decomp2=reassm2)(decomp3=reassm3)(decomp4=reassm4))");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(");
    TEST_EQUAL(status, "Script error on line 4: expected 'decompose_terms = reassemble_terms'; expected form is (MEMORY keyword (decomp1=reassm1)(decomp2=reassm2)(decomp3=reassm3)(decomp4=reassm4))");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0");
    TEST_EQUAL(status, "Script error on line 4: expected '='; expected form is (MEMORY keyword (decomp1=reassm1)(decomp2=reassm2)(decomp3=reassm3)(decomp4=reassm4))");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 =");
    TEST_EQUAL(status, "Script error on line 4: expected 'decompose_terms = reassemble_terms'; expected form is (MEMORY keyword (decomp1=reassm1)(decomp2=reassm2)(decomp3=reassm3)(decomp4=reassm4))");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1");
    TEST_EQUAL(status, "Script error on line 4: expected ')'; expected form is (MEMORY keyword (decomp1=reassm1)(decomp2=reassm2)(decomp3=reassm3)(decomp4=reassm4))");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)");
    TEST_EQUAL(status, "Script error on line 4: expected '('; expected form is (MEMORY keyword (decomp1=reassm1)(decomp2=reassm2)(decomp3=reassm3)(decomp4=reassm4))");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 = B)(0 = C)(0 = D)");
    TEST_EQUAL(status, "Script error on line 4: expected ')'; expected form is (MEMORY keyword (decomp1=reassm1)(decomp2=reassm2)(decomp3=reassm3)(decomp4=reassm4))");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 = B)(0 = C)(0 = D))");
    TEST_EQUAL(status, "Script error: MEMORY rule keyword 'KEY' is not also a keyword in its own right; see Jan 1966 CACM page 41");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 = B)(0 = C)(0 = D))\n(KEY((0)(TEST)))");
    TEST_EQUAL(status, "success");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 = B)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2)");
    TEST_EQUAL(status, "Script error on line 6: keyword 'K2' has no associated body");
    status = read_script("()\n(NONE\n((0)()))\r\n(memory key(0 = but your 1)(0 = b)(0 = c)(0 = d))\n(key((0)(test)))\n(k2=key)");
    TEST_EQUAL(status, "success");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 = B)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2=KEY)\n(MEMORY");
    TEST_EQUAL(status, "Script error on line 7: MEMORY rule already specified");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 = B)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2=KEY)\n(K3 ((A B C) (1 2 3)))");
    TEST_EQUAL(status, "success");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 = B)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2=KEY)\n(K3 ((A B C 0 1 2 3) (1 2 3 4 5 6 7)))");
    TEST_EQUAL(status, "success");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 0)(0 = B)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2=KEY)\n(K3 ((A B C 0 1 2 3) (1 2 3 4 5 6 7)))");
    TEST_EQUAL(status, "Script error on line 4: reassembly index '0' out of range [1..1]");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 2)(0 = B)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2=KEY)\n(K3 ((A B C 0 1 2 3) (1 2 3 4 5 6 7)))");
    TEST_EQUAL(status, "Script error on line 4: reassembly index '2' out of range [1..1]");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 X 0 = 3 2 1)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2=KEY)\n(K3 ((A B C 0 1 2 3) (1 2 3 4 5 6 7)))");
    TEST_EQUAL(status, "success");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 X 0 = 3 2 1 4)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2=KEY)\n(K3 ((A B C 0 1 2 3) (1 2 3 4 5 6 7)))");
    TEST_EQUAL(status, "Script error on line 4: reassembly index '4' out of range [1..3]");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 = B)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2=KEY)\n(K3 ((A B C 0 1 2 3) (0)))");
    TEST_EQUAL(status, "Script error on line 7: reassembly index '0' out of range [1..7]");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 = B)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2=KEY)\n(K3 ((A B C 0 1 2 3) (8)))");
    TEST_EQUAL(status, "Script error on line 7: reassembly index '8' out of range [1..7]");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = BUT YOUR 1)(0 = B)(0 = C)(0 = D))\n(KEY((0)(TEST)))\n(K2=KEY)\n(K3 ((0 (/NOUN FAMILY) 0 (* CAT MAT) 0) (6)))\n(K4=K3)");
    TEST_EQUAL(status, "Script error on line 7: reassembly index '6' out of range [1..5]");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = A)(0 = B)(0 = C)(0 = D))\n(KEY((0 KEY 0)(PRE(4)(=KEY))))\n(K4=KEY)");
    TEST_EQUAL(status, "Script error on line 5: reassembly index '4' out of range [1..3]");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = A)(0 = B)(0 = C)(0 = D))\n(KEY((0)(=K)))\n(K4=KEY)");
    TEST_EQUAL(status, "Script error on line 5: '=K' referenced keyword does not exist");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = A)(0 = B)(0 = C)(0 = D))\n(KEY((0)(=K4)))\n(K4=KEY)");
    TEST_EQUAL(status, "Script error on line 5: '=K4' referenced keyword has no associated transformation rules");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = A)(0 = B)(0 = C)(0 = D))\n(KEY((0)(=K4)))\n(K4=KEY((0)(HELLO)))");
    TEST_EQUAL(status, "success");
    status = read_script("()\n(NONE\n((0)()))\r\n(MEMORY KEY(0 = A)(0 = B)(0 = C)(0 = D))\n(KEY((0)(=K4))\n(=K))\n(K4=KEY((0)(HELLO)))");
    TEST_EQUAL(status, "Script error on line 6: '=K' referenced keyword does not exist");
}


DEF_TEST_FUNC(test_empty_memory_input_bug_segmentation_fault)
{
    // Regression test for segmentation fault in rule_memory::create_memory().

    const char * script_text =
        "()\n"
        "(A\n"
        "    ((0)\n"
        "        (PRE () (=B))))\n" // PRE transforms input into an empty list and then invokes B
        "(B\n"
        "    ((0)\n"
        "        (OK)))\n"
        "(NONE\n"
        "    ((0)\n"
        "        (NONE)))\n"

        // B is the keyword that generates memories, but the input is empty if
        // B was invoked by the PRE rule in A, so there is no last word to hash
        // for the index into the four memory transformations
        "(MEMORY B\n"
        "    (0 = 1)\n"
        "    (0 = 1)\n"
        "    (0 = 1)\n"
        "    (0 = 1))\n";


    elizascript::script s;
    elizascript::read(script_text, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    TEST_EQUAL(eliza.response("A"), "OK");
}


DEF_TEST_FUNC(test_max_transformations)
{
    // Regression test for segmentation fault in rule_memory::create_memory().

    const char * script_text =
        "()\n"

        // unless a transformation limit is set, A invokes A, forever
        "(A (=A))\n"

        // unless a transformation limit is set, B invokes B, forever
        "(B\n"
        "    ((0)\n"
        "        (PRE (X) (=B))))\n"

        // unless a transformation limit is set, C invokes D, D invokes C,... forever
        "(C\n"
        "    ((0)\n"
        "        (PRE (Y) (=D))))\n"
        "(D\n"
        "    ((0)\n"
        "        (PRE (Z) (=C))))\n"

        "(NONE\n"
        "    ((0)\n"
        "        (NONE)))\n"

        "(MEMORY B\n"
        "    (0 = 1)\n"
        "    (0 = 1)\n"
        "    (0 = 1)\n"
        "    (0 = 1))\n";


    elizascript::script s;
    elizascript::read(script_text, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    eliza.set_transformation_limit(50);
    TEST_EQUAL(eliza.response("A"), "--transformation limit reached (set with *maxtran)--");
    TEST_EQUAL(eliza.response("B"), "--transformation limit reached (set with *maxtran)--");
    TEST_EQUAL(eliza.response("C"), "--transformation limit reached (set with *maxtran)--");
}


// perform basic checks on implementation
DEF_TEST_FUNC(script_and_conversation_test)
{
    // script_text is logically identical to the script in the CACM article
    // appendix, but the ordering and whitespace is different so that it can
    // be checked against the output of elizatest::to_string()
    const char * script_text =
        "(HOW DO YOU DO. PLEASE TELL ME YOUR PROBLEM)\n"
        "(ALIKE 10\n"
        "    (=DIT))\n"
        "(ALWAYS 1\n"
        "    ((0)\n"
        "        (CAN YOU THINK OF A SPECIFIC EXAMPLE)\n"
        "        (WHEN)\n"
        "        (WHAT INCIDENT ARE YOU THINKING OF)\n"
        "        (REALLY, ALWAYS)))\n"
        "(AM = ARE\n"
        "    ((0 ARE YOU 0)\n"
        "        (DO YOU BELIEVE YOU ARE 4)\n"
        "        (WOULD YOU WANT TO BE 4)\n"
        "        (YOU WISH I WOULD TELL YOU YOU ARE 4)\n"
        "        (WHAT WOULD IT MEAN IF YOU WERE 4)\n"
        "        (=WHAT))\n"
        "    ((0)\n"
        "        (WHY DO YOU SAY 'AM')\n"
        "        (I DON'T UNDERSTAND THAT)))\n"
        "(ARE\n"
        "    ((0 ARE I 0)\n"
        "        (WHY ARE YOU INTERESTED IN WHETHER I AM 4 OR NOT)\n"
        "        (WOULD YOU PREFER IF I WEREN'T 4)\n"
        "        (PERHAPS I AM 4 IN YOUR FANTASIES)\n"
        "        (DO YOU SOMETIMES THINK I AM 4)\n"
        "        (=WHAT))\n"
        "    ((0 ARE 0)\n"
        "        (DID YOU THINK THEY MIGHT NOT BE 3)\n"
        "        (WOULD YOU LIKE IT IF THEY WERE NOT 3)\n"
        "        (WHAT IF THEY WERE NOT 3)\n"
        "        (POSSIBLY THEY ARE 3)))\n"
        "(BECAUSE\n"
        "    ((0)\n"
        "        (IS THAT THE REAL REASON)\n"
        "        (DON'T ANY OTHER REASONS COME TO MIND)\n"
        "        (DOES THAT REASON SEEM TO EXPLAIN ANYTHING ELSE)\n"
        "        (WHAT OTHER REASONS MIGHT THERE BE)))\n"
        "(BELIEVE DLIST(/BELIEF))\n"
        "(BROTHER DLIST(/FAMILY))\n"
        "(CAN\n"
        "    ((0 CAN I 0)\n"
        "        (YOU BELIEVE I CAN 4 DON'T YOU)\n"
        "        (=WHAT)\n"
        "        (YOU WANT ME TO BE ABLE TO 4)\n"
        "        (PERHAPS YOU WOULD LIKE TO BE ABLE TO 4 YOURSELF))\n"
        "    ((0 CAN YOU 0)\n"
        "        (WHETHER OR NOT YOU CAN 4 DEPENDS ON YOU MORE THAN ON ME)\n"
        "        (DO YOU WANT TO BE ABLE TO 4)\n"
        "        (PERHAPS YOU DON'T WANT TO 4)\n"
        "        (=WHAT)))\n"
        "(CANT = CAN'T)\n"
        "(CERTAINLY\n"
        "    (=YES))\n"
        "(CHILDREN DLIST(/FAMILY))\n"
        "(COMPUTER 50\n"
        "    ((0)\n"
        "        (DO COMPUTERS WORRY YOU)\n"
        "        (WHY DO YOU MENTION COMPUTERS)\n"
        "        (WHAT DO YOU THINK MACHINES HAVE TO DO WITH YOUR PROBLEM)\n"
        "        (DON'T YOU THINK COMPUTERS CAN HELP PEOPLE)\n"
        "        (WHAT ABOUT MACHINES WORRIES YOU)\n"
        "        (WHAT DO YOU THINK ABOUT MACHINES)))\n"
        "(COMPUTERS 50\n"
        "    (=COMPUTER))\n"
        "(DAD = FATHER DLIST(/ FAMILY))\n"
        "(DEUTSCH\n"
        "    (=XFREMD))\n"
        "(DIT\n"
        "    ((0)\n"
        "        (IN WHAT WAY)\n"
        "        (WHAT RESEMBLANCE DO YOU SEE)\n"
        "        (WHAT DOES THAT SIMILARITY SUGGEST TO YOU)\n"
        "        (WHAT OTHER CONNECTIONS DO YOU SEE)\n"
        "        (WHAT DO YOU SUPPOSE THAT RESEMBLANCE MEANS)\n"
        "        (WHAT IS THE CONNECTION, DO YOU SUPPOSE)\n"
        "        (COULD THERE REALLY BE SOME CONNECTION)\n"
        "        (HOW)))\n"
        "(DONT = DON'T)\n"
        "(DREAM 3\n"
        "    ((0)\n"
        "        (WHAT DOES THAT DREAM SUGGEST TO YOU)\n"
        "        (DO YOU DREAM OFTEN)\n"
        "        (WHAT PERSONS APPEAR IN YOUR DREAMS)\n"
        "        (DON'T YOU BELIEVE THAT DREAM HAS SOMETHING TO DO WITH YOUR PROBLEM)\n"
        "        (NEWKEY)))\n"
        "(DREAMED = DREAMT 4\n"
        "    (=DREAMT))\n"
        "(DREAMS = DREAM 3\n"
        "    (=DREAM))\n"
        "(DREAMT 4\n"
        "    ((0 YOU DREAMT 0)\n"
        "        (REALLY, 4)\n"
        "        (HAVE YOU EVER FANTASIED 4 WHILE YOU WERE AWAKE)\n"
        "        (HAVE YOU DREAMT 4 BEFORE)\n"
        "        (=DREAM)\n"
        "        (NEWKEY)))\n"
        "(ESPANOL\n"
        "    (=XFREMD))\n"
        "(EVERYBODY 2\n"
        "    (=EVERYONE))\n"
        "(EVERYONE 2\n"
        "    ((0 (* EVERYONE EVERYBODY NOBODY NOONE) 0)\n"
        "        (REALLY, 2)\n"
        "        (SURELY NOT 2)\n"
        "        (CAN YOU THINK OF ANYONE IN PARTICULAR)\n"
        "        (WHO, FOR EXAMPLE)\n"
        "        (YOU ARE THINKING OF A VERY SPECIAL PERSON)\n"
        "        (WHO, MAY I ASK)\n"
        "        (SOMEONE SPECIAL PERHAPS)\n"
        "        (YOU HAVE A PARTICULAR PERSON IN MIND, DON'T YOU)\n"
        "        (WHO DO YOU THINK YOU'RE TALKING ABOUT)))\n"
        "(FATHER DLIST(/NOUN FAMILY))\n"
        "(FEEL DLIST(/BELIEF))\n"
        "(FRANCAIS\n"
        "    (=XFREMD))\n"
        "(HELLO\n"
        "    ((0)\n"
        "        (HOW DO YOU DO. PLEASE STATE YOUR PROBLEM)))\n"
        "(HOW\n"
        "    (=WHAT))\n"
        "(I = YOU\n"
        "    ((0 YOU (* WANT NEED) 0)\n"
        "        (WHAT WOULD IT MEAN TO YOU IF YOU GOT 4)\n"
        "        (WHY DO YOU WANT 4)\n"
        "        (SUPPOSE YOU GOT 4 SOON)\n"
        "        (WHAT IF YOU NEVER GOT 4)\n"
        "        (WHAT WOULD GETTING 4 MEAN TO YOU)\n"
        "        (WHAT DOES WANTING 4 HAVE TO DO WITH THIS DISCUSSION))\n"
        "    ((0 YOU ARE 0 (*SAD UNHAPPY DEPRESSED SICK) 0)\n"
        "        (I AM SORRY TO HEAR YOU ARE 5)\n"
        "        (DO YOU THINK COMING HERE WILL HELP YOU NOT TO BE 5)\n"
        "        (I'M SURE ITS NOT PLEASANT TO BE 5)\n"
        "        (CAN YOU EXPLAIN WHAT MADE YOU 5))\n"
        "    ((0 YOU ARE 0 (*HAPPY ELATED GLAD BETTER) 0)\n"
        "        (HOW HAVE I HELPED YOU TO BE 5)\n"
        "        (HAS YOUR TREATMENT MADE YOU 5)\n"
        "        (WHAT MAKES YOU 5 JUST NOW)\n"
        "        (CAN YOU EXPLAIN WHY YOU ARE SUDDENLY 5))\n"
        "    ((0 YOU WAS 0)\n"
        "        (=WAS))\n"
        "    ((0 YOU (/BELIEF) YOU 0)\n"
        "        (DO YOU REALLY THINK SO)\n"
        "        (BUT YOU ARE NOT SURE YOU 5)\n"
        "        (DO YOU REALLY DOUBT YOU 5))\n"
        "    ((0 YOU 0 (/BELIEF) 0 I 0)\n"
        "        (=YOU))\n"
        "    ((0 YOU ARE 0)\n"
        "        (IS IT BECAUSE YOU ARE 4 THAT YOU CAME TO ME)\n"
        "        (HOW LONG HAVE YOU BEEN 4)\n"
        "        (DO YOU BELIEVE IT NORMAL TO BE 4)\n"
        "        (DO YOU ENJOY BEING 4))\n"
        "    ((0 YOU (* CAN'T CANNOT) 0)\n"
        "        (HOW DO YOU KNOW YOU CAN'T 4)\n"
        "        (HAVE YOU TRIED)\n"
        "        (PERHAPS YOU COULD 4 NOW)\n"
        "        (DO YOU REALLY WANT TO BE ABLE TO 4))\n"
        "    ((0 YOU DON'T 0)\n"
        "        (DON'T YOU REALLY 4)\n"
        "        (WHY DON'T YOU 4)\n"
        "        (DO YOU WISH TO BE ABLE TO 4)\n"
        "        (DOES THAT TROUBLE YOU))\n"
        "    ((0 YOU FEEL 0)\n"
        "        (TELL ME MORE ABOUT SUCH FEELINGS)\n"
        "        (DO YOU OFTEN FEEL 4)\n"
        "        (DO YOU ENJOY FEELING 4)\n"
        "        (OF WHAT DOES FEELING 4 REMIND YOU))\n"
        "    ((0 YOU 0 I 0)\n"
        "        (PERHAPS IN YOUR FANTASY WE 3 EACH OTHER)\n"
        "        (DO YOU WISH TO 3 ME)\n"
        "        (YOU SEEM TO NEED TO 3 ME)\n"
        "        (DO YOU 3 ANYONE ELSE))\n"
        "    ((0)\n"
        "        (YOU SAY 1)\n"
        "        (CAN YOU ELABORATE ON THAT)\n"
        "        (DO YOU SAY 1 FOR SOME SPECIAL REASON)\n"
        "        (THAT'S QUITE INTERESTING)))\n"
        "(I'M = YOU'RE\n"
        "    ((0 YOU'RE 0)\n"
        "        ( PRE ( YOU ARE 3 ) ( = I ) )))\n"
        "(IF 3\n"
        "    ((0 IF 0)\n"
        "        (DO YOU THINK ITS LIKELY THAT 3)\n"
        "        (DO YOU WISH THAT 3)\n"
        "        (WHAT DO YOU THINK ABOUT 3)\n"
        "        (REALLY, 2 3)))\n"
        "(ITALIANO\n"
        "    (=XFREMD))\n"
        "(LIKE 10\n"
        "    ((0 (*AM IS ARE WAS) 0 LIKE 0)\n"
        "        (=DIT))\n"
        "    ((0)\n"
        "        (NEWKEY)))\n"
        "(MACHINE 50\n"
        "    (=COMPUTER))\n"
        "(MACHINES 50\n"
        "    (=COMPUTER))\n"
        "(MAYBE\n"
        "    (=PERHAPS))\n"
        "(ME = YOU)\n"
        "(MOM = MOTHER DLIST(/ FAMILY))\n"
        "(MOTHER DLIST(/NOUN FAMILY))\n"
        "(MY = YOUR 2\n"
        "    ((0 YOUR 0 (/FAMILY) 0)\n"
        "        (TELL ME MORE ABOUT YOUR FAMILY)\n"
        "        (WHO ELSE IN YOUR FAMILY 5)\n"
        "        (YOUR 4)\n"
        "        (WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR 4))\n"
        "    ((0 YOUR 0)\n"
        "        (YOUR 3)\n"
        "        (WHY DO YOU SAY YOUR 3)\n"
        "        (DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU)\n"
        "        (IS IT IMPORTANT TO YOU THAT 2 3)))\n"
        "(MYSELF = YOURSELF)\n"
        "(NAME 15\n"
        "    ((0)\n"
        "        (I AM NOT INTERESTED IN NAMES)\n"
        "        (I'VE TOLD YOU BEFORE, I DON'T CARE ABOUT NAMES - PLEASE CONTINUE)))\n"
        "(NO\n"
        "    ((0)\n"
        "        (ARE YOU SAYING 'NO' JUST TO BE NEGATIVE)\n"
        "        (YOU ARE BEING A BIT NEGATIVE)\n"
        "        (WHY NOT)\n"
        "        (WHY 'NO')))\n"
        "(NOBODY 2\n"
        "    (=EVERYONE))\n"
        "(NOONE 2\n"
        "    (=EVERYONE))\n"
        "(PERHAPS\n"
        "    ((0)\n"
        "        (YOU DON'T SEEM QUITE CERTAIN)\n"
        "        (WHY THE UNCERTAIN TONE)\n"
        "        (CAN'T YOU BE MORE POSITIVE)\n"
        "        (YOU AREN'T SURE)\n"
        "        (DON'T YOU KNOW)))\n"
        "(REMEMBER 5\n"
        "    ((0 YOU REMEMBER 0)\n"
        "        (DO YOU OFTEN THINK OF 4)\n"
        "        (DOES THINKING OF 4 BRING ANYTHING ELSE TO MIND)\n"
        "        (WHAT ELSE DO YOU REMEMBER)\n"
        "        (WHY DO YOU REMEMBER 4 JUST NOW)\n"
        "        (WHAT IN THE PRESENT SITUATION REMINDS YOU OF 4)\n"
        "        (WHAT IS THE CONNECTION BETWEEN ME AND 4))\n"
        "    ((0 DO I REMEMBER 0)\n"
        "        (DID YOU THINK I WOULD FORGET 5)\n"
        "        (WHY DO YOU THINK I SHOULD RECALL 5 NOW)\n"
        "        (WHAT ABOUT 5)\n"
        "        (=WHAT)\n"
        "        (YOU MENTIONED 5))\n"
        "    ((0)\n"
        "        (NEWKEY)))\n"
        "(SAME 10\n"
        "    (=DIT))\n"
        "(SISTER DLIST(/FAMILY))\n"
        "(SORRY\n"
        "    ((0)\n"
        "        (PLEASE DON'T APOLIGIZE)\n"
        "        (APOLOGIES ARE NOT NECESSARY)\n"
        "        (WHAT FEELINGS DO YOU HAVE WHEN YOU APOLOGIZE)\n"
        "        (I'VE TOLD YOU THAT APOLOGIES ARE NOT REQUIRED)))\n"
        "(THINK DLIST(/BELIEF))\n"
        "(WAS 2\n"
        "    ((0 WAS YOU 0)\n"
        "        (WHAT IF YOU WERE 4)\n"
        "        (DO YOU THINK YOU WERE 4)\n"
        "        (WERE YOU 4)\n"
        "        (WHAT WOULD IT MEAN IF YOU WERE 4)\n"
        "        (WHAT DOES ' 4 ' SUGGEST TO YOU)\n"
        "        (=WHAT))\n"
        "    ((0 YOU WAS 0)\n"
        "        (WERE YOU REALLY)\n"
        "        (WHY DO YOU TELL ME YOU WERE 4 NOW)\n"
        "        (PERHAPS I ALREADY KNEW YOU WERE 4))\n"
        "    ((0 WAS I 0)\n"
        "        (WOULD YOU LIKE TO BELIEVE I WAS 4)\n"
        "        (WHAT SUGGESTS THAT I WAS 4)\n"
        "        (WHAT DO YOU THINK)\n"
        "        (PERHAPS I WAS 4)\n"
        "        (WHAT IF I HAD BEEN 4))\n"
        "    ((0)\n"
        "        (NEWKEY)))\n"
        "(WERE = WAS\n"
        "    (=WAS))\n"
        "(WHAT\n"
        "    ((0)\n"
        "        (WHY DO YOU ASK)\n"
        "        (DOES THAT QUESTION INTEREST YOU)\n"
        "        (WHAT IS IT YOU REALLY WANT TO KNOW)\n"
        "        (ARE SUCH QUESTIONS MUCH ON YOUR MIND)\n"
        "        (WHAT ANSWER WOULD PLEASE YOU MOST)\n"
        "        (WHAT DO YOU THINK)\n"
        "        (WHAT COMES TO YOUR MIND WHEN YOU ASK THAT)\n"
        "        (HAVE YOU ASKED SUCH QUESTIONS BEFORE)\n"
        "        (HAVE YOU ASKED ANYONE ELSE)))\n"
        "(WHEN\n"
        "    (=WHAT))\n"
        "(WHY\n"
        "    ((0 WHY DON'T I 0)\n"
        "        (DO YOU BELIEVE I DON'T 5)\n"
        "        (PERHAPS I WILL 5 IN GOOD TIME)\n"
        "        (SHOULD YOU 5 YOURSELF)\n"
        "        (YOU WANT ME TO 5)\n"
        "        (=WHAT))\n"
        "    ((0 WHY CAN'T YOU 0)\n"
        "        (DO YOU THINK YOU SHOULD BE ABLE TO 5)\n"
        "        (DO YOU WANT TO BE ABLE TO 5)\n"
        "        (DO YOU BELIEVE THIS WILL HELP YOU TO 5)\n"
        "        (HAVE YOU ANY IDEA WHY YOU CAN'T 5)\n"
        "        (=WHAT))\n"
        "    (=WHAT))\n"
        "(WIFE DLIST(/FAMILY))\n"
        "(WISH DLIST(/BELIEF))\n"
        "(WONT = WON'T)\n"
        "(XFREMD\n"
        "    ((0)\n"
        "        (I AM SORRY, I SPEAK ONLY ENGLISH)))\n"
        "(YES\n"
        "    ((0)\n"
        "        (YOU SEEM QUITE POSITIVE)\n"
        "        (YOU ARE SURE)\n"
        "        (I SEE)\n"
        "        (I UNDERSTAND)))\n"
        "(YOU = I\n"
        "    ((0 I REMIND YOU OF 0)\n"
        "        (=DIT))\n"
        "    ((0 I ARE 0)\n"
        "        (WHAT MAKES YOU THINK I AM 4)\n"
        "        (DOES IT PLEASE YOU TO BELIEVE I AM 4)\n"
        "        (DO YOU SOMETIMES WISH YOU WERE 4)\n"
        "        (PERHAPS YOU WOULD LIKE TO BE 4))\n"
        "    ((0 I 0 YOU)\n"
        "        (WHY DO YOU THINK I 3 YOU)\n"
        "        (YOU LIKE TO THINK I 3 YOU - DON'T YOU)\n"
        "        (WHAT MAKES YOU THINK I 3 YOU)\n"
        "        (REALLY, I 3 YOU)\n"
        "        (DO YOU WISH TO BELIEVE I 3 YOU)\n"
        "        (SUPPOSE I DID 3 YOU - WHAT WOULD THAT MEAN)\n"
        "        (DOES SOMEONE ELSE BELIEVE I 3 YOU))\n"
        "    ((0 I 0)\n"
        "        (WE WERE DISCUSSING YOU - NOT ME)\n"
        "        (OH, I 3)\n"
        "        (YOU'RE NOT REALLY TALKING ABOUT ME - ARE YOU)\n"
        "        (WHAT ARE YOUR FEELINGS NOW)))\n"
        "(YOU'RE = I'M\n"
        "    ((0 I'M 0)\n"
        "        ( PRE ( I ARE 3 ) ( = YOU ) )))\n"
        "(YOUR = MY\n"
        "    ((0 MY 0)\n"
        "        (WHY ARE YOU CONCERNED OVER MY 3)\n"
        "        (WHAT ABOUT YOUR OWN 3)\n"
        "        (ARE YOU WORRIED ABOUT SOMEONE ELSES 3)\n"
        "        (REALLY, MY 3)))\n"
        "(YOURSELF = MYSELF)\n"
        "(NONE\n"
        "    ((0)\n"
        "        (I AM NOT SURE I UNDERSTAND YOU FULLY)\n"
        "        (PLEASE GO ON)\n"
        "        (WHAT DOES THAT SUGGEST TO YOU)\n"
        "        (DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS)))\n"
        "(MEMORY MY\n"
        "    (0 YOUR 0 = LETS DISCUSS FURTHER WHY YOUR 3)\n"
        "    (0 YOUR 0 = EARLIER YOU SAID YOUR 3)\n"
        "    (0 YOUR 0 = BUT YOUR 3)\n"
        "    (0 YOUR 0 = DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR 3))\n";


    elizascript::script s;
    elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, s);

    TEST_EQUAL(s.rules.size(), (size_t)67);
    TEST_EQUAL(to_string(s), script_text);

    elizalogic::tagmap tags(elizalogic::collect_tags(s.rules));
    TEST_EQUAL(tags.size(), (size_t)3);
    TEST_EQUAL(join(tags["BELIEF"]), "BELIEVE FEEL THINK WISH");
    TEST_EQUAL(join(tags["FAMILY"]), "BROTHER CHILDREN DAD FATHER MOM MOTHER SISTER WIFE");
    TEST_EQUAL(join(tags["NOUN"]), "FATHER MOTHER");

    /*  I believe that if this code reproduces the exact conversation
        published in the CACM article, using the mechanisms described in
        that article, it is not unreasonable to suppose it is a fairly
        accurate simulation of the original ELIZA. */

    elizalogic::eliza eliza(s.rules, s.mem_rule);
    for (const auto & [prompt, response] : elizatest::weizenbaum_1966_cacm_conversation)
        TEST_EQUAL(eliza.response(prompt), response);


    // how the conversation might have continued...
    // (to extend the test coverage a little)
    const exchange imagined_continuation_hay_2023[] = {
        { "My boyfriend loves me, he's not a bully.",
          "WHY DO YOU SAY YOUR BOYFRIEND LOVES YOU" },

        { "He annoys me sometimes, but I know he cares about me.",
          "YOU SAY YOU KNOW HE CARES ABOUT YOU" },

        { "That's why he wanted me to come here, because he knows I'm unhappy.",
          "WHY DO YOU ASK" },

        { "I didn't.",
          "CAN YOU ELABORATE ON THAT" },

        { "He knows I'm not getting on with my family and thought it would help me if I talked to someone.",
          "DO YOU THINK ITS LIKELY THAT YOU TALKED TO SOMEONE" },

        { "That's why I'm talking to you.",
          "DOES THAT QUESTION INTEREST YOU" },

        { "What question?",
          "WHAT IS IT YOU REALLY WANT TO KNOW" },

        { "How to have a good relationship with my parents.",
          "DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU" },

        { "A brighter future?",
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "If I could get on better with my parents I'd be a lot happier.",
          "DO YOU WISH THAT YOU COULD GET ON BETTER WITH YOUR PARENTS I'D BE A LOT HAPPIER" },

        { "I do.",
          "DO YOU SAY YOU DO FOR SOME SPECIAL REASON" },

        { "Not really.",
          "DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR MOTHER" },

        { "I'll never be as good as my sister in my mom's eyes.",
          "TELL ME MORE ABOUT YOUR FAMILY" },

        { "My sister did better at school than me and she's always got on better with my parents.",
          "WHO ELSE IN YOUR FAMILY DID BETTER AT SCHOOL THAN YOU AND SHE'S ALWAYS GOT ON BETTER WITH YOUR PARENTS" },

        { "It's just me and my sister.",
          "YOUR SISTER" },

        { "That's right.",
          "BUT YOUR MOTHER TAKES CARE OF YOU" },

        { "She does, sure. She's not mean to me. It's just little things she does, "
            "probably without even knowing she's doing them, that make me feel stupid "
            "and not as loved as my sister.",
          "WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR SISTER" },

        { "I don't think she likes me much either.",
          "DON'T YOU REALLY THINK SHE LIKES YOU MUCH EITHER" },

        { "She's older than me and I was always her silly little annoying sister.",
          "WERE YOU REALLY" },

        { "She thought so.",
          "BUT YOUR FATHER" },

        { "He dotes on her too.",
          "PLEASE GO ON" },
    };

    for (const auto & [prompt, response] : imagined_continuation_hay_2023)
        TEST_EQUAL(eliza.response(prompt), response);


    const exchange imagined_not_really_a_turing_test_hay_2026[] = {

        /*  In the 1966 CACM paper Weizenbaum says

            "Some subjects have been very hard to convince that ELIZA
             (with its present script) is not human. This is a striking
             form of Turing's test. What experimental design would make
             it more nearly rigorous and airtight?"

            The Turing test requires a subject to determine which of two
            hidden correspondents is human, and which is a machine.
            Did Weizenbaum conduct such an experiment? It seems unlikely,
            as the "present script" is presumably DOCTOR, which does not
            do too well if one strays from the initial psychiatric
            interview context. For example... */

        { "How much is 2 and 2?",
          "WHY DO YOU ASK" },

        { "Because I want to know.",
          "IS THAT THE REAL REASON" },

        { "Yes.",
          "YOU SEEM QUITE POSITIVE" },

        { "Just tell me what 2 plus 2 equals.",
          "DOES THAT QUESTION INTEREST YOU" },

        { "I'm trying to decide if you are human or not.",
          "DO YOU THINK ITS LIKELY THAT I ARE HUMAN OR NOT" },

        { "Why will you not answer a simple question?",
          "WHAT IS IT YOU REALLY WANT TO KNOW" },

        { "I want to know if you can add 2 and 2.",
          "DO YOU WISH THAT I CAN ADD 2 AND 2" },

        { "Yes, please.",
          "YOU ARE SURE" },

        { "Yes, very sure.",
          "I SEE" },

        { "Good. So what's the answer?",
          "I AM NOT SURE I UNDERSTAND YOU FULLY" }
    
        /*  Naturally, Weizenbaum would have wanted to show ELIZA in a
            good light; if it did not create the illusion of understanding,
            the whole exercise would have been much ado about nothing. */
    };

    {
        elizascript::script s;
        elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, s);
        elizalogic::eliza eliza(s.rules, s.mem_rule);
        for (const auto & [prompt, response] : imagined_not_really_a_turing_test_hay_2026)
            TEST_EQUAL(eliza.response(prompt), response);
    }
}


DEF_TEST_FUNC(test_alternative_men_are_all_alike_convo)
{
    const exchange weizenbaum_alt_men_are_all_alike_convo[] = {

        /*  There is a typewritten paper in Box 8 of Weizenbaum's MIT
            archive giving the following conversation. It's similar
            to the conversation printed in the CACM ELIZA paper, but not
            identical. We don't have the ELIZA script that was used.
            Using Weizenbaum's CACM published script reproduces a similar
            but not identical conversation. The responses printed in the
            Box 8 paper that differ are commented out below.

            (The memory recalled in the last exchange suggests that the
            version of ELIZA used to create this conversation had a
            different 'certain counting mechanism', because at that
            point in the convo, LIMIT has the value 2; the ELIZA
            source we have does not print memories unless LIMIT has
            the value 4.) */

        { "Men are all alike.",
          "IN WHAT WAY" },

        { "They're always bugging us about one thing and another.",
          "CAN YOU THINK OF A SPECIFIC EXAMPLE" },

        { "Well, my boyfriend made me come here.",
          "YOUR BOYFRIEND MADE YOU COME HERE" },

        { "He noticed that I'm depressed much of the time.",
          "I AM SORRY TO HEAR YOU ARE DEPRESSED" },

        { "He's right. I am unhappy.",
          "DO YOU THINK COMING HERE WILL HELP YOU NOT TO BE UNHAPPY" },

        { "Perhaps I could learn to get along with father.",
        // WHY THE UNCERTAIN TONE
          "YOU DON'T SEEM QUITE CERTAIN" },

        { "You are like my father in some ways.",
          "WHAT RESEMBLANCE DO YOU SEE" },

        { "You are very agressive but I don't think you want me to notice that.",
          "WHAT MAKES YOU THINK I AM VERY AGRESSIVE" },

        { "These obvious attempts to steer the conversation makes me angry.",
        // DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR BOYFRIEND MADE YOU COME HERE
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },
    };

    elizascript::script s;
    elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    for (const auto & [prompt, response] : weizenbaum_alt_men_are_all_alike_convo)
        TEST_EQUAL(eliza.response(prompt), response);
}


DEF_TEST_FUNC(test_I_am_very_unhappy_these_days_convo)
{
    const exchange weizenbaum_I_am_very_unhappy_these_days_convo[] = {

        /*  In the MIT Distinctive Collections for ELIZA there is a 
            folder titled "PROPOSAL-COMPUTER SYSTEMS FOR TUTORIAL DIALOGUES"
            dated 12/67. It contains a paper titled

                                ELIZA
                 A Computer Program for the Study of
                Natural Language Communication between
                            Man and Machine
                                  by
                           Joseph Weizenbaum
                          Associate Professor
                Department of Electrical Engineering
                Massachusetts Institute of Technology
                            August 10, 1965

            This paper is very similar to the January 1966 CACM ELIZA
            paper. One of the differences is the "typical conversation,"
            reproduced below, which is not the Men are all alike
            conversation given in the CACM paper. */

        { "I am very unhappy these days.",
        // I AM SORRY TO HEAR YOU ARE UNHAPPY.
          "I AM SORRY TO HEAR YOU ARE UNHAPPY" },

        { "Can you help me, do you think.",
          "YOU BELIEVE I CAN HELP YOU DON'T YOU" },

        { "I don't know what to believe.",
          "DON'T YOU REALLY KNOW WHAT TO BELIEVE" },

        { "Well, what can one believe in.",
          "WHY DO YOU ASK" },
    };

    elizascript::script s;
    elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    for (const auto & [prompt, response] : weizenbaum_I_am_very_unhappy_these_days_convo)
        TEST_EQUAL(eliza.response(prompt), response);
}


DEF_TEST_FUNC(test_every_DOCTOR_response)
{
    const exchange comprehensive_convo[] = {

        // (SORRY
        //     ((0)
        //         (PLEASE DON'T APOLIGIZE)
        //         (APOLOGIES ARE NOT NECESSARY)
        //         (WHAT FEELINGS DO YOU HAVE WHEN YOU APOLOGIZE)
        //         (I'VE TOLD YOU THAT APOLOGIES ARE NOT REQUIRED)))
        { "Sorry, I'm a bit nervous.",
          "PLEASE DON'T APOLIGIZE" },

        // (DONT = DON'T)
        // (CANT = CAN'T)
        // (WONT = WON'T)

        // (REMEMBER 5
        //     ((0 YOU REMEMBER 0)
        //          (DO YOU OFTEN THINK OF 4)
        //          (DOES THINKING OF 4 BRING ANYTHING ELSE TO MIND)
        //          (WHAT ELSE DO YOU REMEMBER)
        //          (WHY DO YOU REMEMBER 4 JUST NOW)
        //          (WHAT IN THE PRESENT SITUATION REMINDS YOU OF 4)
        //          (WHAT IS THE CONNECTION BETWEEN ME AND 4))
        //     ((0 DO I REMEMBER 0)
        //          (DID YOU THINK I WOULD FORGET 5)
        //          (WHY DO YOU THINK I SHOULD RECALL 5 NOW)
        //          (WHAT ABOUT 5)
        //          (=WHAT)
        //          (YOU MENTIONED 5))
        //     ((0)
        //          (NEWKEY)))
        { "I remember The house where I was born, The little window where the sun Came peeping in at morn.",
          "DO YOU OFTEN THINK OF THE HOUSE WHERE YOU WAS BORN" },
        { "Do you remember the Gulf of Mexico?",
          "DID YOU THINK I WOULD FORGET THE GULF OF MEXICO" },

        // (IF 3
        //     ((0 IF 0)
        //         (DO YOU THINK ITS LIKELY THAT 3)
        //         (DO YOU WISH THAT 3)
        //         (WHAT DO YOU THINK ABOUT 3)
        //         (REALLY, 2 3)))
        { "What if the moon is made of cheese?",
          "DO YOU THINK ITS LIKELY THAT THE MOON IS MADE OF CHEESE" },

        // (DREAMT 4
        //     ((0 YOU DREAMT 0)
        //         (REALLY, 4)
        //         (HAVE YOU EVER FANTASIED 4 WHILE YOU WERE AWAKE)
        //         (HAVE YOU DREAMT 4 BEFORE)
        //         (=DREAM)
        //         (NEWKEY)))
        { "I dreamt that I dwelt in marble halls",
          "REALLY, THAT YOU DWELT IN MARBLE HALLS" },

        // (DREAMED = DREAMT 4
        //     (=DREAMT))
        { "I dreamed of you.",
          "HAVE YOU EVER FANTASIED OF I WHILE YOU WERE AWAKE" },

        // (DREAM 3
        //     ((0)
        //         (WHAT DOES THAT DREAM SUGGEST TO YOU)
        //         (DO YOU DREAM OFTEN)
        //         (WHAT PERSONS APPEAR IN YOUR DREAMS)
        //         (DON'T YOU BELIEVE THAT DREAM HAS SOMETHING TO DO WITH YOUR PROBLEM)
        //         (NEWKEY)))
        { "in my dream i was pregnant, but I'm male.",
          "WHAT DOES THAT DREAM SUGGEST TO YOU" },

        // (DREAMS = DREAM 3
        //     (=DREAM))
        { "My dreams are weird.",
          "DO YOU DREAM OFTEN" },

        // (HOW
        //     (=WHAT))
        { "How do you do?",
          "WHY DO YOU ASK" },

        // (WHEN
        //     (=WHAT))
        { "When am I going to be a grown-up?",
          "DOES THAT QUESTION INTEREST YOU" },

        // (ALIKE 10
        //     (=DIT))
        { "he and I are so alike!",
          "IN WHAT WAY" },

        // (SAME 10
        //     (=DIT))
        { "things are not the same between us as they once were",
          "WHAT RESEMBLANCE DO YOU SEE" },

        // (CERTAINLY
        //     (=YES))
        { "Certainly not!",
          "YOU SEEM QUITE POSITIVE" },

        // (FEEL DLIST(/BELIEF))
        // (THINK DLIST(/BELIEF))
        // (BELIEVE DLIST(/BELIEF))
        // (WISH DLIST(/BELIEF))

        // (MEMORY MY
        //     (0 YOUR 0 = LETS DISCUSS FURTHER WHY YOUR 3)
        //     (0 YOUR 0 = EARLIER YOU SAID YOUR 3)
        //     (0 YOUR 0 = BUT YOUR 3)
        //     (0 YOUR 0 = DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR 3))

        // (NONE
        //     ((0)
        //         (I AM NOT SURE I UNDERSTAND YOU FULLY)
        //         (PLEASE GO ON)
        //         (WHAT DOES THAT SUGGEST TO YOU)
        //         (DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS)))

        // (PERHAPS
        //     ((0)
        //         (YOU DON'T SEEM QUITE CERTAIN)
        //         (WHY THE UNCERTAIN TONE)
        //         (CAN'T YOU BE MORE POSITIVE)
        //         (YOU AREN'T SURE)
        //         (DON'T YOU KNOW)))
        { "Perhaps she'll die!",
          "YOU DON'T SEEM QUITE CERTAIN" },

        // (MAYBE
        //     (=PERHAPS))
        { "Maybe it's because I'm a Londoner",
          "WHY THE UNCERTAIN TONE" },

        // (NAME 15
        //     ((0)
        //         (I AM NOT INTERESTED IN NAMES)
        //         (I'VE TOLD YOU BEFORE, I DON'T CARE ABOUT NAMES - PLEASE CONTINUE)))
        { "A rose by any other name would smell as sweet",
          "I AM NOT INTERESTED IN NAMES" },

        // (DEUTSCH
        //     (=XFREMD))
        // (FRANCAIS
        //     (=XFREMD))
        // (ITALIANO
        //     (=XFREMD))
        // (ESPANOL
        //     (=XFREMD))

        // (XFREMD
        //     ((0)
        //         (I AM SORRY, I SPEAK ONLY ENGLISH)))
        { "Parlez-vous Italiano mademoiselle?",
          "I AM SORRY, I SPEAK ONLY ENGLISH" },

        // (HELLO
        //     ((0)
        //         (HOW DO YOU DO.  PLEASE STATE YOUR PROBLEM)))
        { "Hello there!",
          "HOW DO YOU DO. PLEASE STATE YOUR PROBLEM" },

        // (COMPUTER 50
        //     ((0)
        //         (DO COMPUTERS WORRY YOU)
        //         (WHY DO YOU MENTION COMPUTERS)
        //         (WHAT DO YOU THINK MACHINES HAVE TO DO WITH YOUR PROBLEM)
        //         (DON'T YOU THINK COMPUTERS CAN HELP PEOPLE)
        //         (WHAT ABOUT MACHINES WORRIES YOU)
        //         (WHAT DO YOU THINK ABOUT MACHINES)))
        { "what kind of computer flew to the moon",
          "DO COMPUTERS WORRY YOU" },

        // (MACHINE 50
        //     (=COMPUTER))
        { "You have the soul of a new machine.",
          "WHY DO YOU MENTION COMPUTERS" },

        // (MACHINES 50
        //     (=COMPUTER))
        { "Do you think we will find a cybernetic ecology where we are all watched over by machines of loving grace?",
          "WHAT DO YOU THINK MACHINES HAVE TO DO WITH YOUR PROBLEM" },

        // (COMPUTERS 50
        //     (=COMPUTER))
        { "Pablo Picasso said \"Computers are useless. They can only give you answers.\"",
          "DON'T YOU THINK COMPUTERS CAN HELP PEOPLE" },

        // (AM = ARE
        //     ((0 ARE YOU 0)
        //         (DO YOU BELIEVE YOU ARE 4)
        //         (WOULD YOU WANT TO BE 4)
        //         (YOU WISH I WOULD TELL YOU YOU ARE 4)
        //         (WHAT WOULD IT MEAN IF YOU WERE 4)
        //         (=WHAT))
        //     ((0)
        //         (WHY DO YOU SAY 'AM')
        //         (I DON'T UNDERSTAND THAT)))
        { "Am I a lost cause?",
          "DO YOU BELIEVE YOU ARE A LOST CAUSE" },
        { "Never am, no.",
          "WHY DO YOU SAY 'AM'" },

        // (ARE
        //     ((0 ARE I 0)
        //         (WHY ARE YOU INTERESTED IN WHETHER I AM 4 OR NOT)
        //         (WOULD YOU PREFER IF I WEREN'T 4)
        //         (PERHAPS I AM 4 IN YOUR FANTASIES)
        //         (DO YOU SOMETIMES THINK I AM 4)
        //         (=WHAT))
        //     ((0 ARE 0)
        //         (DID YOU THINK THEY MIGHT NOT BE 3)
        //         (WOULD YOU LIKE IT IF THEY WERE NOT 3)
        //         (WHAT IF THEY WERE NOT 3)
        //         (POSSIBLY THEY ARE 3)))
        { "Are you mad?",
          "WHY ARE YOU INTERESTED IN WHETHER I AM MAD OR NOT" },
        { "Humans eh? Are we nuts?",
          "DID YOU THINK THEY MIGHT NOT BE WE NUTS" },

        // (YOUR = MY
        //     ((0 MY 0)
        //         (WHY ARE YOU CONCERNED OVER MY 3)
        //         (WHAT ABOUT YOUR OWN 3)
        //         (ARE YOU WORRIED ABOUT SOMEONE ELSES 3)
        //         (REALLY, MY 3)))
        { "Your words are starting to annoy me.",
          "WHY ARE YOU CONCERNED OVER MY WORDS ARE STARTING TO ANNOY YOU" },

        // (WAS 2
        //     ((0 WAS YOU 0)
        //         (WHAT IF YOU WERE 4)
        //         (DO YOU THINK YOU WERE 4)
        //         (WERE YOU 4)
        //         (WHAT WOULD IT MEAN IF YOU WERE 4)
        //         (WHAT DOES ' 4 ' SUGGEST TO YOU)
        //         (=WHAT))
        //     ((0 YOU WAS 0)
        //         (WERE YOU REALLY)
        //         (WHY DO YOU TELL ME YOU WERE 4 NOW)
        //         (PERHAPS I ALREADY KNEW YOU WERE 4))
        //     ((0 WAS I 0)
        //         (WOULD YOU LIKE TO BELIEVE I WAS 4)
        //         (WHAT SUGGESTS THAT I WAS 4)
        //         (WHAT DO YOU THINK)
        //         (PERHAPS I WAS 4)
        //         (WHAT IF I HAD BEEN 4))
        //     ((0)
        //         (NEWKEY)))
        { "Was I wrong to speak my mind?",
          "WHAT IF YOU WERE WRONG TO SPEAK YOUR MIND" },
        { "I was telling you about my crazy idea",
          "WERE YOU REALLY" },
        { "That was you trying to make me feel better?",
          "WOULD YOU LIKE TO BELIEVE I WAS TRYING TO MAKE YOU FEEL BETTER" },
        { "That was the problem we had to solve when we found out.",
          "WHAT IS IT YOU REALLY WANT TO KNOW" },

        // (WERE = WAS
        //     (=WAS))
        { "Were you going to tell me how to feel better about myself?",
          "WHAT SUGGESTS THAT I WAS GOING TO TELL YOU HOW TO FEEL BETTER ABOUT YOURSELF" },

        // (ME = YOU)

        // (YOU'RE = I'M
        //     ((0 I'M 0)
        //         (PRE (I ARE 3) (=YOU))))
        { "You're mad at me",
          "WHAT MAKES YOU THINK I AM MAD AT YOU" },

        // (I'M = YOU'RE
        //     ((0 YOU'RE 0)
        //         (PRE (YOU ARE 3) (=I))))
        { "I'm a good girl, I am.",
          "IS IT BECAUSE YOU ARE A GOOD GIRL THAT YOU CAME TO ME" },

        // (MYSELF = YOURSELF)
        // (YOURSELF = MYSELF)

        // (MOTHER DLIST(/NOUN FAMILY))
        // (MOM = MOTHER DLIST(/ FAMILY))
        // (DAD = FATHER DLIST(/ FAMILY))
        // (FATHER DLIST(/NOUN FAMILY))
        // (SISTER DLIST(/FAMILY))
        // (BROTHER DLIST(/FAMILY))
        // (WIFE DLIST(/FAMILY))
        // (CHILDREN DLIST(/FAMILY))

        // (I = YOU
        //     ((0 YOU (* WANT NEED) 0)
        //         (WHAT WOULD IT MEAN TO YOU IF YOU GOT 4)
        //         (WHY DO YOU WANT 4)
        //         (SUPPOSE YOU GOT 4 SOON)
        //         (WHAT IF YOU NEVER GOT 4)
        //         (WHAT WOULD GETTING 4 MEAN TO YOU)
        //         (WHAT DOES WANTING 4 HAVE TO DO WITH THIS DISCUSSION))
        //     ((0 YOU ARE 0 (*SAD UNHAPPY DEPRESSED SICK ) 0)
        //         (I AM SORRY TO HEAR YOU ARE 5)
        //         (DO YOU THINK COMING HERE WILL HELP YOU NOT TO BE 5)
        //         (I'M SURE ITS NOT PLEASANT TO BE 5)
        //         (CAN YOU EXPLAIN WHAT MADE YOU 5))
        //     ((0 YOU ARE 0 (*HAPPY ELATED GLAD BETTER) 0)
        //         (HOW HAVE I HELPED YOU TO BE 5)
        //         (HAS YOUR TREATMENT MADE YOU 5)
        //         (WHAT MAKES YOU 5 JUST NOW)
        //         (CAN YOU EXPLAIN WHY YOU ARE SUDDENLY 5))
        //     ((0 YOU WAS 0)
        //         (=WAS))
        //     ((0 YOU (/BELIEF) YOU 0)
        //         (DO YOU REALLY THINK SO)
        //         (BUT YOU ARE NOT SURE YOU 5)
        //         (DO YOU REALLY DOUBT YOU 5))
        //     ((0 YOU 0 (/BELIEF) 0 I 0)
        //         (=YOU))
        //     ((0 YOU ARE 0)
        //         (IS IT BECAUSE YOU ARE 4 THAT YOU CAME TO ME)
        //         (HOW LONG HAVE YOU BEEN 4)
        //         (DO YOU BELIEVE IT NORMAL TO BE 4)
        //         (DO YOU ENJOY BEING 4))
        //     ((0 YOU (* CAN'T CANNOT) 0)
        //         (HOW DO YOU KNOW YOU CAN'T 4)
        //         (HAVE YOU TRIED)
        //         (PERHAPS YOU COULD 4 NOW)
        //         (DO YOU REALLY WANT TO BE ABLE TO 4))
        //     ((0 YOU DON'T 0)
        //         (DON'T YOU REALLY 4)
        //         (WHY DON'T YOU 4)
        //         (DO YOU WISH TO BE ABLE TO 4)
        //         (DOES THAT TROUBLE YOU))
        //     ((0 YOU FEEL 0)
        //         (TELL ME MORE ABOUT SUCH FEELINGS)
        //         (DO YOU OFTEN FEEL 4)
        //         (DO YOU ENJOY FEELING 4)
        //         (OF WHAT DOES FEELING 4 REMIND YOU))
        //     ((0 YOU 0 I 0)
        //         (PERHAPS IN YOUR FANTASY WE 3 EACH OTHER)
        //         (DO YOU WISH TO 3 ME)
        //         (YOU SEEM TO NEED TO 3 ME)
        //         (DO YOU 3 ANYONE ELSE))
        //     ((0)
        //         (YOU SAY 1)
        //         (CAN YOU ELABORATE ON THAT)
        //         (DO YOU SAY 1 FOR SOME SPECIAL REASON)
        //         (THAT'S QUITE INTERESTING)))
        { "I need to understand why I'm unhappy",
          "WHAT WOULD IT MEAN TO YOU IF YOU GOT TO UNDERSTAND WHY YOU'RE UNHAPPY" },
        { "I know I am sick in the head",
          "I AM SORRY TO HEAR YOU ARE SICK" },
        { "I am not a happy bunny",
          "HOW HAVE I HELPED YOU TO BE HAPPY" },
        { "I were flummoxed",
          "WHY DO YOU TELL ME YOU WERE FLUMMOXED NOW" },
        { "I think I should go.",
          "DO YOU REALLY THINK SO" },
        { "I feel you understand me.",
          "WHY DO YOU THINK I UNDERSTAND YOU" },
        { "I am so lonely now.",
          "HOW LONG HAVE YOU BEEN SO LONELY NOW" },
        { "I cannot believe he really loves me.",
          "HOW DO YOU KNOW YOU CAN'T BELIEVE HE REALLY LOVES YOU" },
        { "I don't get out much now I'm old.",
          "DON'T YOU REALLY GET OUT MUCH NOW YOU'RE OLD" },
        { "I feel lost",
          "TELL ME MORE ABOUT SUCH FEELINGS" },
        { "I hate you",
          "PERHAPS IN YOUR FANTASY WE HATE EACH OTHER" },
        { "I can talk the hind leg off a donkey.",
          "YOU SAY YOU CAN TALK THE HIND LEG OFF A DONKEY" },

        // (YOU = I
        //     ((0 I REMIND YOU OF 0)
        //         (=DIT))
        //     ((0 I ARE 0)
        //         (WHAT MAKES YOU THINK I AM 4)
        //         (DOES IT PLEASE YOU TO BELIEVE I AM 4)
        //         (DO YOU SOMETIMES WISH YOU WERE 4)
        //         (PERHAPS YOU WOULD LIKE TO BE 4))
        //     ((0 I 0 YOU)
        //         (WHY DO YOU THINK I 3 YOU)
        //         (YOU LIKE TO THINK I 3 YOU - DON'T YOU)
        //         (WHAT MAKES YOU THINK I 3 YOU)
        //         (REALLY, I 3 YOU)
        //         (DO YOU WISH TO BELIEVE I 3 YOU)
        //         (SUPPOSE I DID 3 YOU - WHAT WOULD THAT MEAN)
        //         (DOES SOMEONE ELSE BELIEVE I 3 YOU))
        //     ((0 I 0)
        //         (WE WERE DISCUSSING YOU - NOT ME)
        //         (OH, I 3)
        //         (YOU'RE NOT REALLY TALKING ABOUT ME - ARE YOU)
        //         (WHAT ARE YOUR FEELINGS NOW)))
        { "You remind me of the old days.",
          "WHAT DOES THAT SIMILARITY SUGGEST TO YOU" },
        { "You are wrong about that!",
          "DOES IT PLEASE YOU TO BELIEVE I AM WRONG ABOUT THAT" },
        { "Clearly you hate me.",
          "YOU LIKE TO THINK I HATE YOU - DON'T YOU" },
        { "You failed to grasp the nettle.",
          "WE WERE DISCUSSING YOU - NOT ME" },

        // (YES
        //     ((0)
        //         (YOU SEEM QUITE POSITIVE)
        //         (YOU ARE SURE)
        //         (I SEE)
        //         (I UNDERSTAND)))
        { "Yes, I think so.",
          "YOU ARE SURE" },

        // (NO
        //     ((0)
        //         (ARE YOU SAYING 'NO' JUST TO BE NEGATIVE)
        //         (YOU ARE BEING A BIT NEGATIVE)
        //         (WHY NOT)
        //         (WHY 'NO')))
        { "No, I don't want to go out with you.",
          "ARE YOU SAYING 'NO' JUST TO BE NEGATIVE" },

        // (MY = YOUR 2
        //     ((0 YOUR 0 (/FAMILY) 0)
        //         (TELL ME MORE ABOUT YOUR FAMILY)
        //         (WHO ELSE IN YOUR FAMILY 5)
        //         (YOUR 4)
        //         (WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR 4))
        //     ((0 YOUR 0)
        //         (YOUR 3)
        //         (WHY DO YOU SAY YOUR 3)
        //         (DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU)
        //         (IS IT IMPORTANT TO YOU THAT 2 3)))
        { "My brother ate my hamster.",
          "TELL ME MORE ABOUT YOUR FAMILY" },
        { "Oh my head hurts!",
          "YOUR HEAD HURTS" },

        // (CAN
        //     ((0 CAN I 0)
        //         (YOU BELIEVE I CAN 4 DON'T YOU)
        //         (=WHAT)
        //         (YOU WANT ME TO BE ABLE TO 4)
        //         (PERHAPS YOU WOULD LIKE TO BE ABLE TO 4 YOURSELF))
        //     ((0 CAN YOU 0)
        //         (WHETHER OR NOT YOU CAN 4 DEPENDS ON YOU MORE THAN ON ME)
        //         (DO YOU WANT TO BE ABLE TO 4)
        //         (PERHAPS YOU DON'T WANT TO 4)
        //         (=WHAT)))
        { "Can you believe it!",
          "YOU BELIEVE I CAN BELIEVE IT DON'T YOU" },
        { "Can I have a glass of water?",
          "WHETHER OR NOT YOU CAN HAVE A GLASS OF WATER DEPENDS ON YOU MORE THAN ON ME" },

        // (WHAT
        //     ((0)
        //         (WHY DO YOU ASK)
        //         (DOES THAT QUESTION INTEREST YOU)
        //         (WHAT IS IT YOU REALLY WANT TO KNOW)
        //         (ARE SUCH QUESTIONS MUCH ON YOUR MIND)
        //         (WHAT ANSWER WOULD PLEASE YOU MOST)
        //         (WHAT DO YOU THINK)
        //         (WHAT COMES TO YOUR MIND WHEN YOU ASK THAT)
        //         (HAVE YOU ASKED SUCH QUESTIONS BEFORE)
        //         (HAVE YOU ASKED ANYONE ELSE)))
        { "What an idiot.",
          "ARE SUCH QUESTIONS MUCH ON YOUR MIND" },

        // (BECAUSE
        //     ((0)
        //         (IS THAT THE REAL REASON)
        //         (DON'T ANY OTHER REASONS COME TO MIND)
        //         (DOES THAT REASON SEEM TO EXPLAIN ANYTHING ELSE)
        //         (WHAT OTHER REASONS MIGHT THERE BE)))
        { "Because then she would know I loved her.",
          "IS THAT THE REAL REASON" },

        // (WHY
        //     ((0 WHY DON'T I 0)
        //         (DO YOU BELIEVE I DON'T 5)
        //         (PERHAPS I WILL 5 IN GOOD TIME)
        //         (SHOULD YOU 5 YOURSELF)
        //         (YOU WANT ME TO 5)
        //         (=WHAT))
        //     ((0 WHY CAN'T YOU 0)
        //         (DO YOU THINK YOU SHOULD BE ABLE TO 5)
        //         (DO YOU WANT TO BE ABLE TO 5)
        //         (DO YOU BELIEVE THIS WILL HELP YOU TO 5)
        //         (HAVE YOU ANY IDEA WHY YOU CAN'T 5)
        //         (=WHAT))
        //     (=WHAT))
        { "Why don't you just switch off your television set and go and do something less boring instead?",
          "DO YOU BELIEVE I DON'T JUST SWITCH OFF MY TELEVISION SET AND GO AND DO SOMETHING LESS BORING INSTEAD" },
        { "why cant i eat cookies in bed",
          "DO YOU THINK YOU SHOULD BE ABLE TO EAT COOKIES IN BED" },
        { "why can't people get along?",
          "WHAT ANSWER WOULD PLEASE YOU MOST" },

        // (EVERYONE 2
        //     ((0 (* EVERYONE EVERYBODY NOBODY NOONE) 0)
        //         (REALLY, 2)
        //         (SURELY NOT 2)
        //         (CAN YOU THINK OF ANYONE IN PARTICULAR)
        //         (WHO, FOR EXAMPLE)
        //         (YOU ARE THINKING OF A VERY SPECIAL PERSON)
        //         (WHO, MAY I ASK)
        //         (SOMEONE SPECIAL PERHAPS)
        //         (YOU HAVE A PARTICULAR PERSON IN MIND, DON'T YOU)
        //         (WHO DO YOU THINK YOU'RE TALKING ABOUT)))
        { "Everyone can get lost!",
          "REALLY, EVERYONE" },

        // (EVERYBODY 2
        //     (= EVERYONE))
        { "Everybody hates me.",
          "SURELY NOT EVERYBODY" },

        // (NOBODY 2
        //     (= EVERYONE))
        { "Nobody loves me.",
          "CAN YOU THINK OF ANYONE IN PARTICULAR" },

        // (NOONE 2
        //     (= EVERYONE))
        { "Noone cares",
          "WHO, FOR EXAMPLE" },

        // (ALWAYS 1
        //     ((0)
        //         (CAN YOU THINK OF A SPECIFIC EXAMPLE)
        //         (WHEN)
        //         (WHAT INCIDENT ARE YOU THINKING OF)
        //         (REALLY, ALWAYS)))
        { "The postman always rings twice.",
          "CAN YOU THINK OF A SPECIFIC EXAMPLE" },

        // (LIKE 10
        //     ((0 (*AM IS ARE WAS) 0 LIKE 0)
        //         (=DIT))
        //     ((0)
        //         (NEWKEY)))
        { "She was not like the others.",
          "WHAT OTHER CONNECTIONS DO YOU SEE" },
        { "she wasn't like you",
          "OH, I" }
    };


    elizascript::script s;
    elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    for (const auto & [prompt, response] : comprehensive_convo)
        TEST_EQUAL(eliza.response(prompt), response);
}


DEF_TEST_FUNC(test_busy_beaver_turing_machine)
{
    /*  4-state, 2-symbol busy beaver

                 A   B   C   D
            0   1RB 1LA 1RH 1RD
            1   1LB 0LC 1LD 0RA

        Result: 0 0 1 0 1 1 1 1 1 1 1 1 1 1 1 1 0 0 (107 steps, thirteen "1"s total)
        https://en.wikipedia.org/wiki/Busy_beaver
    */

    const char * script_text =
        "()\n"

        "(START\n"
        "    ((0)\n"
        "        (PRE (' O ') (=QA))))\n"

                                                                // state   read    write   move    state'
        "(QA\n"
        "    ((' 0) (PRE (O ' 2) (=QA)))\n"
        "    ((0 ') (PRE (1 ' O) (=QA)))\n"
        "    ((0 1 ' O ' 1 0) (PRE (1   2   I ' 6 ' 7) (=QB)))   ; QA      O       I       right   QB\n"
        "    ((0 1 ' I ' 1 0) (PRE (1 ' 2 ' I   6   7) (=QB))))  ; QA      I       I       left    QB\n"

        "(QB\n"
        "    ((' 0) (PRE (O ' 2) (=QB)))\n"
        "    ((0 ') (PRE (1 ' O) (=QB)))\n"
        "    ((0 1 ' O ' 1 0) (PRE (1 ' 2 ' I   6   7) (=QA)))   ; QB      O       I       left    QA\n"
        "    ((0 1 ' I ' 1 0) (PRE (1 ' 2 ' O   6   7) (=QC))))  ; QB      O       I       left    QC\n"

        "(QC\n"
        "    ((' 0) (PRE (O ' 2) (=QC)))\n"
        "    ((0 ') (PRE (1 ' O) (=QC)))\n"
        "    ((0 1 ' O ' 1 0) (PRE (1   2   I ' 6 ' 7) (=QHALT))); QC      O       I       right   QHALT\n"
        "    ((0 1 ' I ' 1 0) (PRE (1 ' 2 ' I   6   7) (=QD))))  ; QC      I       I       left    QD\n"

        "(QD\n"
        "    ((' 0) (PRE (O ' 2) (=QD)))\n"
        "    ((0 ') (PRE (1 ' O) (=QD)))\n"
        "    ((0 1 ' O ' 1 0) (PRE (1   2   I ' 6 ' 7) (=QD)))   ; QD      O       I       right   QD\n"
        "    ((0 1 ' I ' 1 0) (PRE (1   2   O ' 6 ' 7) (=QA))))  ; QD      O       I       right   QA\n"

        "(QHALT\n"
        "    ((0)\n"
        "        (1)))\n"

        "(TURING\n"
        "    ((0)\n"
        "        (MACHINE)))\n"

        "(MEMORY TURING\n"
        "    (0 = TURING MACHINE)\n"
        "    (0 = TURING MACHINE)\n"
        "    (0 = TURING MACHINE)\n"
        "    (0 = TURING MACHINE))\n"

        "(NONE\n"
        "    ((0)\n"
        "        (NONE)))\n";

    elizascript::script s;
    elizascript::read(script_text, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    TEST_EQUAL(eliza.response("START"), "O I ' O ' I I I I I I I I I I I I O");
}


DEF_TEST_FUNC(test_boston_globe_1966_convo)
{
    const exchange boston_globe_1966_conversation[] = {

        /* A conversation printed on page 15 of The Boston Globe,
           22 September 1966 by Robert L. Levey who visited MIT and talked
           to the "doctor." We don't have the ELIZA script that was used.
           Using Weizenbaum's CACM published script reproduces a similar
           but not identical conversation. The responses printed in the
           newspaper that differ are commented out below.

           Note the similarity to weizenbaum_communications_explosion_1967_conversation. */

        { "hello.",
          "HOW DO YOU DO. PLEASE STATE YOUR PROBLEM" },

        { "my foot hurts",
        //"TELL ME ABOUT YOUR PAINS IN GENERAL"
          "YOUR FOOT HURTS" },

        { "it aches mostly around the toes",
          "EARLIER YOU SAID YOUR FOOT HURTS" },

        { "right",
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "what is your problem",
          "WHY DO YOU ASK" },

        { "because",
          "IS THAT THE REAL REASON" },

        { "no - i was simply picking on you",
        //"LET'S TRY TO GO ON"
          "WERE YOU REALLY" },

        { "what can i do about my toes",
        //"YOUR TOES"
          "WHY DO YOU SAY YOUR TOES" },

        { "they still hurt",
        //"DOES ANY PART OF YOUR BODY HURT YOU"
          "PLEASE GO ON" },

        { "some vague pains in the chest",
        //"PLEASE GO ON"
          "WHAT DOES THAT SUGGEST TO YOU" },

        { "the head bothers me too sometimes",
          "EARLIER YOU SAID YOUR TOES" },

        { "you wanted to know what else hurt me",
          "WHY DO YOU THINK I WANTED TO KNOW WHAT ELSE HURT YOU" },

        { "you are the doctor",
          "WHAT MAKES YOU THINK I AM THE DOCTOR" },

        { "the operator of this machine assured me that you were the doctor",
          "DO COMPUTERS WORRY YOU" },

        { "in general or in specific",
        //"PERHAPS YOU PREFER NOT TO DISCUSS IT"
          "DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS" },

        { "i am enjoying myself",
        //"IS IT BECAUSE YOU ARE ENJOYING YOURSELF THAT YOU CAME HERE"
          "IS IT BECAUSE YOU ARE ENJOYING YOURSELF THAT YOU CAME TO ME" },

        { "i was looking for greater enjoyment when i came to you",
        //"WERE YOU REALLY"
          "WHY DO YOU TELL ME YOU WERE LOOKING FOR GREATER ENJOYMENT WHEN YOU CAME TO I NOW" },

        { "yes - do you think i am being sarcastic",
        //"YOU SEEM QUITE SURE"
          "YOU SEEM QUITE POSITIVE" },

        { "not sure - just confident",
        //"WHAT DOES THAT SUGGEST TO YOU"
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "superiority",
        //"DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS"
          "PLEASE GO ON" },

        { "more and more every moment",
        //"TELL ME MORE ABOUT SUCH FEELINGS"
          "WHAT DOES THAT SUGGEST TO YOU" },

        { "would you understand",
          "WE WERE DISCUSSING YOU - NOT ME" },

        { "i also feel you don't really want to help me",
          "YOU LIKE TO THINK I DON'T REALLY WANT TO HELP YOU - DON'T YOU" },

        { "i don't like to feel it",
          "DON'T YOU REALLY LIKE TO FEEL IT" },

        { "no",
          "ARE YOU SAYING 'NO' JUST TO BE NEGATIVE" },

        { "yes",
        //"YOU'RE PLAYING GAMES - I WON'T RESPOND UNTIL YOU QUIT"
          "YOU ARE SURE" },

        { "treat me immediately",
        //"DOES ANY PART OF YOUR BODY HURT YOU"
          "DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS" },

        { "all parts hurt and then some",
        //"WHAT DOES THAT SUGGEST TO YOU"
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "maladjustment",
        //"DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS"
          "PLEASE GO ON" },

        { "no",
        //"WHY NOT"
          "YOU ARE BEING A BIT NEGATIVE" },

        { "because you are putting me on",
          "DON'T ANY OTHER REASONS COME TO MIND" },

        { "yes - you seem arrogant and silly",
        //"I UNDERSTAND"
          "I SEE" },

        { "you would",
        //"YOU'RE NOT REALLY TALKING ABOUT ME ARE YOU"
          "OH, I WOULD" },

        { "who else",
        //"I AM NOT SURE I UNDERSTAND YOU FULLY"
          "WHAT DOES THAT SUGGEST TO YOU" },

        { "i am calling you a fink",
        //"HOW LONG HAVE YOU BEEN CALLING ME A FINK"
          "HOW LONG HAVE YOU BEEN CALLING I A FINK" },

        { "since you started behaving unethically",
        //"WHAT ARE YOUR FEELINGS NOW"
          "YOU'RE NOT REALLY TALKING ABOUT ME - ARE YOU" },

        { "i despise you",
        //"PERHAPS IN YOUR FANTASY WE STILL DESPISE TOGETHER"
          "PERHAPS IN YOUR FANTASY WE DESPISE EACH OTHER" },

        { "perhaps i actually despise myself",
          "YOU DON'T SEEM QUITE CERTAIN" },

        { "i feel more unsure as the moments pass",
        //"DO YOU OFTEN FEEL MORE UNSURE AS THE MOMENTS PASS"
          "TELL ME MORE ABOUT SUCH FEELINGS" },

        { "you are losing control of your mind",
          "DOES IT PLEASE YOU TO BELIEVE I AM LOSING CONTROL OF MY MIND" },

        { "you are more to be pitied than censured",
          "DO YOU SOMETIMES WISH YOU WERE MORE TO BE PITIED THAN CENSURED" },

        { "i've had enough - goodbye",
        //"DOES ANY PART OF YOUR BODY HURT YOU"
          "DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS" },
    };

    elizascript::script s;
    elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    for (const auto & [prompt, response] : boston_globe_1966_conversation)
        TEST_EQUAL(eliza.response(prompt), response);
}


DEF_TEST_FUNC(test_the_communications_explosion_1967_convo)
{
    const exchange weizenbaum_communications_explosion_1967_conversation[] = {

        /* A short clip of Joseph Weizenbaum demonstrating ELIZA
           in the 1967 documentary

                        The Communications EXPLOSION
                          A production of CBS NEWS
                (c) MCMLXVII COLUMBIA BROADCASTING SYSTEM INC.

           https://archive.org/details/thecommunicationsexplosion

           We don't have the ELIZA script that was used, but note
           the similarity to boston_globe_1966_conversation. */

        //r doctor
        //W 1315.5
        //"PLEASE GO AHEAD NOW"

        { "Doctor, my head hurts",
        //"TELL ME ABOUT YOUR PAINS IN GENERAL"
          "YOUR HEAD HURTS" },

        { "My toe hurts too",
        //"YOU SEE SOME PSYCHOLOGICAL REASON WHY YOUR TOE SHOULD PAIN YOU"
          "WHY DO YOU SAY YOUR TOE HURTS TOO" },

        { "No I don't",
        // Weizenbaum says the response is "DON'T YOU REALLY", but
        // the film seems to show a response that begins
        // "HOW DO YOU THINK I <obscured>". Since the film is
        // clearly edited, it's likely that the response was
        // "DON'T YOU REALLY" as Weizenbaum says, followed by
        // further exchanges we don't see that end with
        // "HOW DO YOU THINK I <obscured>". Having said that,
        // Weizenbaum's input immediately before "HOW DO YOU
        // THINK I <obscured>" does seem to be "No I don't".
        // Would Weizenbaum really have read ELIZA's response,
        // looked at the camera, and said it said something else?
          "ARE YOU SAYING 'NO' JUST TO BE NEGATIVE" },

        { "How much is 2 and 2",
          "WHY DO YOU ASK" },

        { "Because I want to know",
          "IS THAT THE REAL REASON" },

        // The film then jumps to what appears to be a demonstration
        // of 1967 ELIZA, perhaps running the ARITHM script. The edit
        // does not make this clear, so viewers may assume it's the
        // end of the conversation with ELIZA/DOCTOR. 

        //<obscured>
        //"Please compute the <obscured>"
        //"IT'S         1860.821273"
        //"Thank you"
        //"YOU'RE QUITE WELCOME , COME AGAIN"
        //"R 1.600+9.700"
    };

    elizascript::script s;
    elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    for (const auto & [prompt, response] : weizenbaum_communications_explosion_1967_conversation)
        TEST_EQUAL(eliza.response(prompt), response);
}


DEF_TEST_FUNC(test_the_peter_g_neumann_1966_convo)
{

    const exchange the_peter_g_neumann_1966_conversation[] = {

        /* A conversation between Peter G. Neumann (https://en.wikipedia.org/wiki/Peter_G._Neumann)
           and ELIZA, probably from sometime around 1966. Extracts from Jeff Shrager's ELIZAGen.org:

                Provenance notes (updated by JCS 2026-07-18):

                This original printout of a conversation between
                Peter G Neumann (1932-2026) and Joseph Weizenbaum's
                MAD-SLIP ELIZA was discovered by Paul McJones
                (Computer History Museum) among Neumann's papers
                in July 2026. Various details and contemporaneous
                notes [1] suggest that it was actually between
                Neumann and some version of Weizenbaum's original
                ELIZA, running on MIT's 7094 CTSS OS around 1966,
                although it is not clear which exact script and
                ELIZA version was being used. 

                Excerpts of this conversation appeared in an
                article in the Christian Science Monitor [2],
                and a similar conversation, apparently using a
                similar script, appeared in an article in the
                Boston Globe in 1966 [3]. 

                McJones reported the discovery to Jeff Shrager
                (ELIZAGen.org). Neumann's estate approved the
                public release of the conversation, with the
                redactions. Although the estate did not dictate
                a copyright, Shrager suggested CCBY [4].

                References:

                [1] A hand-written note by PGN on the draft of
                the Harmon article that McJones found next to
                the conversation printout read: "Includes PGN
                dialogue with ELIZA!"

                [2] Harmon, LD (1981) Artificial intelligence:
                accent is on artificial. The Christian Science
                Monitor. Feb. 24, 1981. Retrieved on 2026-07-17
                from https://www.csmonitor.com/1981/0224/022445.html

                [3] Levey, R. (1966, Sep 22). Dr. computer is a
                fink. Boston Globe (1960-) Retrieved on 2026-07-17
                from https://www.proquest.com/newspapers/dr-computer-is-fink/docview/366132157/se-2

                [4] Creative Commons CC-BY License (v. 4.0).
                Free to share and adapt with attribution.
                Retrieved on 2026-07-17 from https://creativecommons.org/licenses/by

                ~~~ end of extracts ~~~


           Some text was printed off the edge of the paper (or image of
           the paper) or was lost between the sheets. Where I have guessed
           at what the original text said, based on the bits that remain,
           I have added the comment "missing parts assumed."

           We don't have the ELIZA script that was used. Note
           the similarity to boston_globe_1966_conversation.

           Original responses that are not reproduced are commented out. */


        //W 1454.4
        //I'M A DOCTOR AND I'D LIKE VERY MUCH TO HELP YOU IF I CAN . PLEASE TELL ME WHAT YOUR PROBLEM IS . //(missing parts assumed)

        {
        //"i want to wi#rite music."
        // I assume the # indicates the deletion of the previous character.
        // Note that I'm not suggesting that ELIZA sees the #; I'm suggesting
        // that the terminal or some other part of the low-level IO system
        // provides a backspace function and ELIZA sees only the edited text.
          "i want to write music.",                                 //  2 (= the value of LIMIT immediately after reading input)
          "WHAT WOULD IT MEAN TO YOU IF YOU GOT TO WRITE MUSIC" },

        { "i would be happy",                                       //   3
          "YOU SAY YOU WOULD BE HAPPY" },

        { "yes.",                                                   //    4
        //"YOU SEEM QUITE SURE"
          "YOU SEEM QUITE POSITIVE" },

        { "yes",                                                    // 1
        //"LET'S CONTINUE"
          "YOU ARE SURE" },

        {
        //"o,k@o.k."
        // I assume the @ indicates the deletion of the entire input up to that point.
        // As with # above, I think this is a low-level IO function.
          "o.k.",                                                   //  2
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "i hate my dog",                                          //   3
          "YOUR DOG" },

        { "he loves somebody else",                                 //    4
          "BUT YOUR DOG" },                                         //    recalled memory

        { "he loves my cat",                                        // 1
          "WHY DO YOU SAY YOUR CAT" },

        { "my mother loves my cat",                                 //  2
        //"TELL ME MORE ABOUT YOUR FAMILY
        // WHY HAVEN'T YOU SPOKEN OF YOUR FATHER , FOR EXAMPLE"
          "TELL ME MORE ABOUT YOUR FAMILY" },

        { "he's dead",                                              //   3
        //"DOES ANY PART OF YOUR BODY HURT YOU"
          "PLEASE GO ON" },

        //{ "yes...my nose"
        //  "DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU" },

        // The response here appears to come from the MY keyword, not
        // the YES keyword, whereas 1966 ELIZA would use the latter.
        //
        // This conversation is being conducted via a teletype that
        // prints directly onto paper and cannot erase what it has
        // already printed. On some systems there is a backspace function
        // that reprints the character just erased. But we saw in the
        // very first user input that this system appears to print a
        // # to indicate that the previous character was erased. So
        // it seems likely that the three periods were transmitted to
        // ELIZA. If 1966 ELIZA parsed the whole input it would divide
        // it into four subclauses: (YES .)(.)(.)(MY NOSE). Since the
        // first subclause contains a keyword, YES, that would be
        // used to generate the response. The version of ELIZA being
        // used here appears to behave differently. Perhaps related
        // is the "ISN'T THERE SOMEONE ELSE YOU WISH TO LOVE" response
        // later in this conversation and the "Yes, a terrible dream
        // always wakes me" in weizenbaum_the_mind_machines_1978_conversation.
        //
        // Below I've assumed those periods are absent, which is probably
        // not a true recreation of the conversation.

        { "yes my nose",                                            //    4
          "DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU" },

        { "my ears",                                                // 1
          "IS IT IMPORTANT TO YOU THAT YOUR EARS" },

        { "you are a stupid doctor",                                //  2
          "WHAT MAKES YOU THINK I AM A STUPID DOCTOR" },

        { "you don't know anything",                                //   3
        //"WE WERE DISCUSSING YOU NOT ME"
          "WE WERE DISCUSSING YOU - NOT ME" },

        { "i don't know anything either",                           //    4
          "DON'T YOU REALLY KNOW ANYTHING EITHER" },

        { "no",                                                     // 1
          "ARE YOU SAYING 'NO' JUST TO BE NEGATIVE" },

        { "no",                                                     //  2
        //"PLEASE EXPLAIN WHY YOU SAY 'NO'"
          "YOU ARE BEING A BIT NEGATIVE" },

        { "i love you",                                             //   3
        //"PERHAPS IN YOUR FANTASY WE LOVE TOGETHER"
          "PERHAPS IN YOUR FANTASY WE LOVE EACH OTHER" },

        { "i love you truly",                                       //    4
          "DO YOU WISH TO LOVE ME" },

        //{ "yes",
        //  "ISN'T THERE SOMEONE ELSE YOU WISH TO LOVE" },

        // There are two strange things here:
        //
        // (1) The response to the input "yes" seems to invoke
        // something said earlier, a little like the recalled
        // memories we see several times in this conversation.
        // (2) Soon after this exchange we see a genuine
        // recalled memory, "BUT YOUR CAT", but this occurs when
        // LIMIT is 3, not 4.
        //
        // I think a possible explanation for both is that
        // somehow text has been lost:
        //
        // (a) We don't see the actual response to the "yes" input.
        // (b) We don't see the input that produced the response
        // "ISN'T THERE SOMEONE ELSE YOU WISH TO LOVE".
        //
        // I've imagined these two exchanges below:

        { "yes",                                                    // 1
          "I SEE" },    // (a) assumed missing response

        { "i love you", // (b) assumed missing input                //  2
        //"ISN'T THERE SOMEONE ELSE YOU WISH TO LOVE"
          "YOU SEEM TO NEED TO LOVE ME" },

        { "yes",                                                    //   3
          "I UNDERSTAND" },

        { "i love my fater",                                        //    4
                                            // in the printout, the input seems to be followed by a blank line,
          "YOUR FATER"
                       },                   // as does the output

        { "my father",                                              // 1
          "WHO ELSE IN YOUR FAMILY" },

        { "i like pancakes",                                        //  2
          "CAN YOU ELABORATE ON THAT" },

        { "with maple syrup",                                       //   3
        //"PLEASE GO ON"
          "WHAT DOES THAT SUGGEST TO YOU" },

        { "dog mother father sister cat",                           //    4
          "BUT YOUR CAT" },                                         //    recalled memory

        { "cat dog mother father",                                  // 1
        //"WHAT DOES THAT SUGGEST TO YOU"
          "DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS" },

        { "sex",                                                    //  2
        //"DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS"
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "yes",                                                    //   3
        //"VERY WELL THEN"
          "YOU SEEM QUITE POSITIVE" },

        { "shall we go on",                                         //    4
          "BUT YOUR MOTHER LOVES YOUR CAT" },                       //    recalled memory

        { "yes. she has a catasstrophy.",                           // 1
        //"YOU ARE PLAYING GAMES I WON'T RESPOND UNTIL YOU QUIT"
          "YOU ARE SURE" },

        { "i love poetry too",                                      //  2
          "DO YOU SAY YOU LOVE POETRY TOO FOR SOME SPECIAL REASON" },

        { "no",                                                     //   3
          "WHY NOT" },

        { "what if i had said yes",                                 //    4
          "DO YOU THINK ITS LIKELY THAT YOU HAD SAID YES" },

        { "no",                                                     // 1
        //"WHAT ARE YOUR FEELINGS WHEN YOU SAY NO TO THAT"
          "WHY 'NO'" },

        { "negative",                                               //  2
        //"I AM NOT SURE I UNDERSTAND YOU FULLY"
          "PLEASE GO ON" },

        { "i hate maple syrup",                                     //   3
          "THAT'S QUITE INTERESTING" },

        { "i love my wife",                                         //    4
          "YOUR WIFE" },

        { "i hate my wife",                                         // 1
          "WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR WIFE" },

        { "love",                                                   //  2
        //"DOES ANY PART OF YOUR BODY HURT YOU"
          "WHAT DOES THAT SUGGEST TO YOU" },

        { "my REDACTED",                                            //    3 (some text was redacted by the copyright holder)
          "WHY DO YOU SAY YOUR REDACTED" },

        { "it is sore",                                             //     4
          "BUT YOUR NOSE" },                                        //     recalled memory

        { "that was before",                                        // 1
        //"PLEASE CONTINUE"
          "DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS" },

        { "do you like sex",                                        //  2
        //"OH , I LIKE SEX"
          "OH, I LIKE SEX" },

        { "do you like women",                                      //   3
        //"YOU'RE NOT REALLY TALKING ABOUT ME ARE YOU"
          "YOU'RE NOT REALLY TALKING ABOUT ME - ARE YOU" },

        { "yes",                                                    //    4
        //"YOU'RE POSITIVE"
          "I SEE" },

        { "yes",                                                    // 1
        //"YOU'RE PLAYING GAMES I WON'T RESPOND UNTIL YOU QUIT"
          "I UNDERSTAND" },

        { "do you like men",                                        //  2 (missing parts assumed)
          "WHAT ARE YOUR FEELINGS NOW" },

        { "sad",                                                    //   3
        //"PLEASE GO ON"
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "i am very sad",                                          //    4
          "I AM SORRY TO HEAR YOU ARE SAD" },

        { "do you like pancakes",                                   // 1
        //"WE WERE DISCUSSING YOU NOT ME"
          "WE WERE DISCUSSING YOU - NOT ME" },

        { "i hate your mother",                                     //  2
          "YOU SAY YOU HATE MY MOTHER" },

        { "she smells",                                             //   3
        //"WHAT DOES THAT SUGGEST TO YOU"
          "PLEASE GO ON" },

        { "garbage",                                                //    4
          "LETS DISCUSS FURTHER WHY YOUR EARS" },                   //    recalled memory

        { "my ears hurt from standing on them",                     // 1
        //"TELL ME ABOUT YOUR PAINS IN GENERAL"
          "DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU" },

        {
        //"i cann't sleep@i can't sleep"
          "i can't sleep",                                          //  2
          "HOW DO YOU KNOW YOU CAN'T SLEEP" },

        { "i am awake all night",                                   //   3
          "IS IT BECAUSE YOU ARE AWAKE ALL NIGHT THAT YOU CAME TO ME" },

        { "yes",                                                    //    4
        //"YOU SEEM QUITE SURE"
          "YOU SEEM QUITE POSITIVE" },

        { "positive",                                               // 1
        //"DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS"
          "WHAT DOES THAT SUGGEST TO YOU" },

        { "yes",                                                    //  2
        //"I UNDERSTAND"
          "YOU ARE SURE" },

        {
        //"can you help me sll#eep"
          "can you help me sleep",                                  //   3
          "YOU BELIEVE I CAN HELP YOU SLEEP DON'T YOU" },

        { "yes",                                                    //    4
        //"VERY WELL THEN"
          "I SEE" },

        { "should i drink more",                                    // 1
          "CAN YOU ELABORATE ON THAT" },

        { "should i get drunk to sleep",                            //  2
          "DO YOU SAY SHOULD YOU GET DRUNK TO SLEEP FOR SOME SPECIAL REASON" },

        { "i can't sleep",                                          //   3
          "HAVE YOU TRIED" },

        { "yes",                                                    //    4
        //"YOU'RE POSITIVE"
          "I UNDERSTAND" },

        { "yes",                                                    // 1
        //"YOU'RE PLAYING GAMES I WON'T RESPOND UNTIL YOU QUIT"
          "YOU SEEM QUITE POSITIVE" },

        { "you are a fink",                                         //  2
          "DOES IT PLEASE YOU TO BELIEVE I AM A FINK" },

        { "yes",                                                    //   3
        //"YOU SEEM QUITE SURE"
          "YOU ARE SURE" },

        { "no",                                                     //    4
        //"I SEE , YOU'RE NOT SURE"
          "ARE YOU SAYING 'NO' JUST TO BE NEGATIVE" },

        { "maybe",                                                  // 1
          "YOU DON'T SEEM QUITE CERTAIN" },

        { "no",                                                     //  2
        //"ARE YOU SAYING 'NO' JUST TO BE NEGATIVE"
          "YOU ARE BEING A BIT NEGATIVE" },

        { "yes",                                                    //   3
        //"YOU'RE PLAYING GAMES I WON'T RESPOND UNTIL YOU QUIT"
          "I SEE" },

        { "i like sex",                                             //    4
          "THAT'S QUITE INTERESTING" },

        {
        //"do I#you i#like to stand on your head"
          "do you like to stand on your head",                      // 1
        //"OH , I LIKE TO STAND ON MY HEAD"
          "OH, I LIKE TO STAND ON MY HEAD" },

        { "i eat too much",                                         //  2
          "YOU SAY YOU EAT TOO MUCH" },

        { "i drink too much",                                       //   3
          "CAN YOU ELABORATE ON THAT" },

        { "i get drunk",                                            //    4
          "DO YOU SAY YOU GET DRUNK FOR SOME SPECIAL REASON" },

        { "i like whiskey",                                         // 1
          "THAT'S QUITE INTERESTING" },

        { "i hate whiskey",                                         //  2
          "YOU SAY YOU HATE WHISKEY" },

        { "i like whiskey",                                         //   3 (missing parts assumed)
          "CAN YOU ELABORATE ON THAT" },

        { "i swallow the ice cubes",                                //    4
          "DO YOU SAY YOU SWALLOW THE ICE CUBES FOR SOME SPECIAL REASON" },

        { "they are good",                                          // 1
          "DID YOU THINK THEY MIGHT NOT BE GOOD" },

        { "yes",                                                    //  2
          "I UNDERSTAND" },

        {
        //"my father hurs#ts"
          "my father hurts",                                        //   3
        //"TELL ME MORE ABOUT YOUR FAMILY
        // IS THERE ANYONE OF WHOME YOU ARE ESPECIALLY FOND"
          "TELL ME MORE ABOUT YOUR FAMILY" },

        { "my mother",                                              //    4
          "WHO ELSE IN YOUR FAMILY" },

        { "my sister",                                              // 1
          "YOUR SISTER" },

        { "yes. she screws",                                        //  2
        //"VERY WELL THEN"
          "YOU SEEM QUITE POSITIVE" },

        { "do you screw",                                           //   3
        //"YOU'RE NOT REALLY TALKING ABOUT ME ARE YOU"
          "YOU'RE NOT REALLY TALKING ABOUT ME - ARE YOU" },

        { "no",                                                     //    4
          "WHY NOT" },

        { "do you screw",                                           // 1
          "WHAT ARE YOUR FEELINGS NOW" },

        { "hot",                                                    //  2
        //"I AM NOT SURE I UNDERSTAND YOU FULLY"
          "DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS" },

        { "do you take baths",                                      //   3
        //"WE WERE DISCUSSING YOU NOT ME"
          "WE WERE DISCUSSING YOU - NOT ME" },

        { "do i take baths",                                        //    4
          "THAT'S QUITE INTERESTING" },

        { "i hate baths",                                           // 1
          "YOU SAY YOU HATE BATHS" },

        { "water is evil",                                          //  2
        //"DOES ANY PART OF YOUR BODY HURT YOU"
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "my teeth",                                               //   3
        //"DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU"
          "IS IT IMPORTANT TO YOU THAT YOUR TEETH" },

        { "my cat",                                                 //    4
        //"IS IT IMPORTANT TO YOU THAT YOUR CAT"
          "YOUR CAT" },

        { "yes",                                                    // 1
        //"YOU'RE POSITIVE"
          "YOU ARE SURE" },

        { "yes",                                                    //  2
        //"YOU'RE PLAYING GAMES I WON'T RESPOND UNTIL YOU QUIT"
          "I SEE" },

        { "i love ice cream",                                       //   3
          "CAN YOU ELABORATE ON THAT" },

        { "orange sherbet especially",                              //    4
          "DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR FATER" },// recalled memory

        {
        //"my a#father"
          "my father",                                              // 1
          "WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR FATHER" },

        { "girls",                                                  //  2
          "PLEASE GO ON" },

        { "more girls",                                             //   3
          "WHAT DOES THAT SUGGEST TO YOU" },

        {
        //"m#still mpre girls"
          "still mpre girls",                                       //    4 ("mpre" is original typo)
        //"DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR FATHER"// recalled memory
          "BUT YOUR FATHER" },                                          // "FATHER" hashed to different value?

        { "i like bridges",                                         // 1
          "DO YOU SAY YOU LIKE BRIDGES FOR SOME SPECIAL REASON" },

        { "they are high",                                          //  2
          "WOULD YOU LIKE IT IF THEY WERE NOT HIGH" },

        { "no",                                                     //   3
        //"WHAT ARE YOUR FEELINGS WHEN YOU SAY NO TO THAT"
          "WHY 'NO'" },

        { "up yours",                                               //    4
        //"DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR WIFE"  // recalled memory
          "LETS DISCUSS FURTHER WHY YOUR WIFE" },                       // "WIFE" hashed to different value?

        { "no",                                                     // 1
        //"PLEASE EXPLAIN WHY YOU SAY 'NO'"
          "ARE YOU SAYING 'NO' JUST TO BE NEGATIVE" },

        { "go home",                                                //  2
          "DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS" },

        // the conversation appears to end here near the bottom of the seventh page of the printout
    };


    elizascript::script s;
    elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    for (const auto & [prompt, response] : the_peter_g_neumann_1966_conversation)
        TEST_EQUAL(eliza.response(prompt), response);
}


DEF_TEST_FUNC(test_weizenbaum_1978_convo)
{
    const exchange weizenbaum_the_mind_machines_1978_conversation[] = {

        /* A short clip of Joseph Weizenbaum demonstrating ELIZA
           in the documentary

                                  NOVA
                            The Mind Machines
                    (c) WGBH Educational Foundation 1978
                Publisher: Time-Life Multimedia, New York, 1979

           https://archive.org/details/themindmachines/themindmachinesreel1.mov
           (accessed 6 August 2026)
           https://archive.org/details/TheMindMachines_201901
           (accessed 19 August 2026)

           Weizenbaum appears to be sitting at a DEC VT50 video terminal
           of some kind. We hear typing and see text appear on the screen.

           The narrator says, "The patient - here Weizenbaum - types
           in a complaint, and the program in the role of psychiatrist,
           responds."

           Luckily, Weizenbaum is here to clarify, telling us, "I would deny
           that there's any important sense, non-negligible sense, in which
           the program understands. It certainly creates the illusion of
           understanding, there's no question about that. But we have to
           understand that that illusion is an attribution that the person
           conversing with the program contributes to the conversation;
           it's not a function of the program itself."

           We don't have the ELIZA script that was used. */


        // The program is invoked by typing DOCTOR at a '>' prompt.
        //   >DOCTOR
        // The program startup is not shown.

        { "I have great trouble sleeping.",
        //"YOU SAY YOU HAVE GREAT TROUBLE SLEEPING."                // note the full stop
          "YOU SAY YOU HAVE GREAT TROUBLE SLEEPING" },

        { "Yes, a terrible dream always wakes me.",
        //"DID A TERRIBLE DREAM WAKE YOU RECENTLY?"
          "YOU SEEM QUITE POSITIVE" },
        // Notes:
        //
        // (1) The response contains a question mark.
        // 1966 ELIZA's responses don't end with punctuation.
        //
        // (2) "wakes" (plural) in the input becomes "WAKE" in the response.
        //
        // (3) Although I assume YES is a keyword, and it's
        // followed by a comma, it is the text after that that is
        // used to generate the response. See also "yes...my nose"
        // in the_peter_g_neumann_1966_conversation.

        { "Last night I dreamt my dad beat me.",
        //"TELL ME MORE ABOUT YOUR FAMILY."
          "REALLY, YOUR FATHER BEAT YOU" },

        { "Money, that's it.",
        //"PLEASE GO ON."
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "Dad is very rich.",
        //"DOES IT BOTHER YOU THAT YOUR FATHER IS VERY RICH?"
          "PLEASE GO ON" },

        { "You probably have lots of money too.",
        // response not shown
          "WE WERE DISCUSSING YOU - NOT ME" },

        // --- end of the Weizenbaum segment of the film ---
    };

    elizascript::script s;
    elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    for (const auto & [prompt, response] : weizenbaum_the_mind_machines_1978_conversation)
        TEST_EQUAL(eliza.response(prompt), response);
}


DEF_TEST_FUNC(test_weizenbaum_march_1965_conversations)
{
    /* In Joseph Weizenbaum's MIT archive there is a folder titled
       "Conversation - March 5, 1965" containing a hand-annotated
       printout of an ELIZA conversation, along with a purple ink
       (presumably mimeographed) version of the same conversation -
       perhaps a lecture handout. See MIT archive 02-000311054.pdf.

       We don't have the ELIZA script used to generate this
       conversation. I've modified the script found in Weizenbaum's
       MIT archive 02-000311051.pdf just enough to recreate it. */

    const char * script =

    /*  Transcript of an ELIZA script printed in a listing following the ELIZA
        source code in MIT archive document 02-000311051.pdf. The listing was
        found in a folder titled COMPUTER CONVERSATIONS 1965 and has the header

            "PRINT,T0109,2531,.TAPE.,100      T0109 2531    1748.8     03/06"

        The date the listing was printed is therefore assumed to be 6 March 1965.

        This is a verbatim transcript except for whitespace, which has been
        changed for readability. In addition, changes to the script to make
        the March 5, 1965 conversation work are noted in comments. */

        "(HOW DO YOU DO.  I AM THE DOCTOR.  PLEASE SIT DOWN AT THE TYPEWRITER AND TELL ME YOUR PROBLEM.)\n"
        "\n"
        "(IF 3\n"
        "    ((0 IF 0)\n"
        "        (DO YOU THINK ITS LIKELY THAT 3)\n"
        "        (DO YOU WISH THAT 3)\n"
        "        (WHAT DO YOU THINK ABOUT 3)\n"
        "        (REALLY, 2 3)))\n"
        "\n"
        "(HOW\n"
        "    (=WHAT))\n"
        "\n"
        //[3] If WHEN links to WHAT you get the wrong response, "WHY DO YOU ASK."
        //    Remove this link and you get the required answer.
        //"(WHEN\n"
        //"    (=WHAT))\n"
        "\n"
        "(MEMORY MY\n"
        "    (0 YOUR 0 = LETS DISCUSS FURTHER WHY YOUR 3)\n"
        "    (0 YOUR 0 = EARLIER YOU SAID YOUR 3)\n"
        "    (0 YOUR 0 = BUT YOUR 3)\n"
        //[2] This one is a puzzle. The word being HASHed is "HERE". We know from the
        //    1966 script and published conversation that HASH("HERE", 2) = 3. (Assuming
        //    the same mechanism is being used in both.) So, I've just swapped this
        //    message for the (0 YOUR 0 = YOU SAID YOUR 3).
        //        "    (0 YOUR 0 = DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR 3))\n"
        "    (0 YOUR 0 = YOU SAID YOUR 3))\n"
        "\n"
        "(NONE\n"
        "    ((0)\n"
        "        (I AM NOT SURE I UNDERSTAND YOU FULLY)\n"
        "        (PLEASE GO ON)\n"
        "        (WHAT DOES THAT SUGGEST TO YOU)\n"
        "        (DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS)))\n"
        "\n"
        "(PERHAPS\n"
        "    ((0)\n"
        //[4] "AND MAYBE NOT" doesn't appear in the script, so I added it.
        "        (AND MAYBE NOT)\n"
        "        (YOU DON'T SEEM QUITE CERTAIN)\n"
        "        (WHY THE UNCERTAIN TONE)\n"
        "        (CAN'T YOU BE MORE POSITIVE)\n"
        "        (YOU AREN'T SURE)\n"
        "        (DON'T YOU KNOW)))\n"
        "\n"
        "(MAYBE\n"
        "    (=PERHAPS))\n"
        "\n"
        "(AM = ARE\n"
        "    ((0 ARE YOU 0)\n"
        "        (DO YOU BELIEVE YOU ARE 4)\n"
        "        (WOULD YOU WANT TO BE 4)\n"
        "        (YOU WISH I WOULD TELL YOU YOU ARE 4)\n"
        "        (WHAT WOULD IT MEAN IF YOU WERE 4))\n"
        "    ((0)\n"
        "        (WHY DO YOU SAY 'AM')\n"
        "        (I DON'T UNDERSTAND THAT)))\n"
        "\n"
        "(ARE = AM\n"
        "    ((0 AM I 0)\n"
        "        (WHY ARE YOU INTERESTED IN WHETHER I AM 4 OR NOT)\n"
        "        (WOULD YOU PREFER IF I WEREN'T 4)\n"
        "        (PERHAPS I AM 4 IN YOUR FANTASIES)\n"
        "        (DO YOU SOMETIMES THINK I AM 4))\n"
        "    ((0 AM 0)\n"
        "        (DID YOU THINK THEY MIGHT NOT BE 3)\n"
        "        (WOULD YOU LIKE IT IF THEY WERE NOT 3)\n"
        "        (WHAT IF THEY WERE NOT 3)\n"
        "        (POSSIBLY THEY ARE 3)))\n"
        "\n"
        "(YOUR = MY\n"
        "    ((0 MY 0)\n"
        "        (WHY ARE YOU CONCERNED OVER MY 3)\n"
        "        (WHAT ABOUT YOUR OWN 3)\n"
        "        (ARE YOU WORRIED ABOUT SOMEONE ELSES 3)\n"
        "        (REALLY, MY 3)))\n"
        "\n"
        "(WAS = WERE)\n"
        "(WERE = WAS)\n"
        "(ME = YOU)\n"
        "(YOU'RE = I'M)\n"
        "(I'M = YOU'RE)\n"
        "(MYSELF = YOURSELF)\n"
        "(YOURSELF = MYSELF)\n"
        "\n"
        "(MOTHER DLIST(/NOUN FAMILY))\n"
        "(FATHER DLIST(/NOUN FAMILY))\n"
        "(SISTER DLIST(/FAMILY))\n"
        "(BROTHER DLIST(/FAMILY))\n"
        "(WIFE DLIST(/FAMILY))\n"
        "(CHILDREN DLIST(/FAMILY))\n"
        "\n"
        "(I = YOU\n"
        "    ((0 YOU ARE 0 I 0)\n"
        "        (PERHAPS YOU ARE 4 SOMEONE ELSE)\n"
        "        (ARE YOU 4 ANYONE)\n"
        "        (ARE YOU 4 ANYONE IN YOUR FAMILY)\n"
        "        (PERHAPS YOU WISH I WERE 4 YOU 6))\n"
        "    ((0 YOU ARE 0)\n"
        "        (IS IT BECAUSE YOU ARE 4 THAT YOU CAME TO ME)\n"
        "        (HOW LONG HAVE YOU BEEN 4)\n"
        "        (DO YOU BELIEVE IT NORMAL TO BE 4)\n"
        "        (DO YOU ENJOY BEING 4))\n"
        "    ((0 YOU CAN'T 0)\n"
        "        (HOW DO YOU KNOW YOU CAN'T 4)\n"
        "        (HAVE YOU TRIED)\n"
        "        (PERHAPS YOU COULD 4 NOW)\n"
        "        (DO YOU REALLY WANT TO BE ABLE TO 4))\n"
        "    ((0 YOU DON'T 0)\n"
        "        (DON'T YOU REALLY 4)\n"
        "        (WHY DON'T YOU 4)\n"
        "        (DO YOU WISH TO BE ABLE TO 4)\n"
        "        (DOES THAT TROUBLE YOU))\n"
        "    ((0 YOU FEEL 0)\n"
        "        (TELL ME MORE ABOUT SUCH FEELINGS)\n"
        "        (DO YOU OFTEN FEEL 4)\n"
        "        (DO YOU ENJOY FEELING 4)\n"
        "        (OF WHAT DOES FEELING 4 REMIND YOU))\n"
        "    ((0 YOU 0 I 0)\n"
        "        (PERHAPS IN YOUR FANTASY WE 3 EACH OTHER)\n"
        "        (DO YOU WISH TO 3 ME)\n"
        "        (YOU SEEM TO NEED TO 3 ME)\n"
        "        (DO YOU 3 ANYONE ELSE))\n"
        "    ((0)\n"
        "        (YOU SAY 1)\n"
        "        (CAN YOU ELABORATE ON THAT)\n"
        "        (DO YOU SAY 1 FOR SOME SPECIAL REASON)\n"
        "        (THAT'S QUITE INTERESTING)))\n"
        "\n"
        "(YOU = I\n"
        "    ((0 I 0 YOU 0)\n"
        "        (WHY DO YOU THINK I 3 YOU)\n"
        "        (DID YOUR PARENTS 3 YOU))\n"
        "    ((0 I AM 0)\n"
        "        (WHAT MAKES YOU THINK I AM 4)\n"
        "        (DOES IT PLEASE YOU TO BELIEVE I AM 4)\n"
        "        (DO YOU SOMETIMES WISH YOU WERE 4)\n"
        "        (PERHAPS YOU WOULD LIKE TO BE 4))\n"
        "    ((0 I 0)\n"
        "        (WE WERE DISCUSSING YOU - NOT ME)\n"
        "        (OH, I 3)\n"
        "        (YOU'RE NOT REALLY TALKING ABOUT ME - ARE YOU)\n"
        "        (WHAT ARE YOUR FEELINGS NOW)))\n"
        "\n"
        "(YES\n"
        "    ((0)\n"
        "        (YOU SEEM QUITE POSITIVE)\n"
        "        (YOU ARE SURE)\n"
        "        (I SEE)\n"
        "        (I UNDERSTAND)))\n"
        "\n"
        "(NO\n"
        "    ((0)\n"
        "        (ARE YOU SAYING 'NO' JUST TO BE NEGATIVE)\n"
        "        (YOU ARE BEING A BIT NEGATIVE)\n"
        "        (WHY NOT)\n"
        "        (WHY 'NO')))\n"
        "\n"
        "(MY = YOUR\n"
        "    ((0 YOUR 0 (/FAMILY) 0)\n"
        "        (TELL ME MORE ABOUT YOUR FAMILY)\n"
        "        (WHO ELSE IN YOUR FAMILY 5)\n"
        "        (YOUR 4)\n"
        "        (WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR 4))\n"
        "    ((0 YOUR 0)\n"
        "        (YOUR 3)\n"
        "        (WHY DO YOU SAY YOUR 3)\n"
        "        (DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU)\n"
        "        (IS IT IMPORTANT TO YOU THAT 2 3)))\n"
        "\n"
        "(CAN\n"
        "    ((0 CAN I 0)\n"
        "        (YOU BELIEVE I CAN 4 DON'T YOU)\n"
        "        (YOU WANT ME TO BE ABLE TO 4)\n"
        "        (PERHAPS YOU WOULD LIKE TO BE ABLE TO 4 YOURSELF))\n"
        "    ((0 CAN YOU 0)\n"
        "        (WHETHER OR NOT YOU CAN 4 DEPENDS ON YOU MORE THAN ON ME)\n"
        "        (DO YOU WANT TO BE ABLE TO 4)\n"
        "        (PERHAPS YOU DON'T WANT TO 4)))\n"
        "\n"
        "(WHAT\n"
        "    ((0)\n"
        "        (WHY DO YOU ASK)\n"
        "        (DOES THAT QUESTION INTEREST YOU)\n"
        "        (WHAT IS IT YOU REALLY WANT TO KNOW)\n"
        "        (ARE SUCH QUESTIONS MUCH ON YOUR MIND)\n"
        "        (WHAT ANSWER WOULD PLEASE YOU MOST)\n"
        "        (WHAT DO YOU THINK)\n"
        "        (WHAT COMES TO YOUR MIND WHEN YOU ASK THAT)\n"
        "        (HAVE YOU ASKED SUCH QUESTIONS BEFORE)\n"
        "        (HAVE YOU ASKED ANYONE ELSE)))\n"
        "\n"
        "(BECAUSE\n"
        "    ((0)\n"
        "        (IS THAT THE REAL REASON)\n"
        "        (DON'T ANY OTHER REASONS COME TO MIND)\n"
        "        (DOES THAT REASON SEEM TO EXPLAIN ANYTHING ELSE)\n"
        "        (WHAT OTHER REASONS MIGHT THERE BE)))\n"
        "\n"
        "(WHY\n"
        "    ((0 WHY DON'T I 0)\n"
        "        (DO YOU BELIEVE I DON'T 5)\n"
        "        (PERHAPS I WILL 5 IN GOOD TIME)\n"
        "        (SHOULD YOU 5 YOURSELF)\n"
        "        (YOU WANT ME TO 5))\n"
        "    ((0 WHY CAN'T YOU 0)\n"
        "        (DO YOU THINK YOU SHOULD BE ABLE TO 5)\n"
        "        (DO YOU WANT TO BE ABLE TO 5)\n"
        "        (DO YOU BELIEVE THIS WILL HELP YOU TO 5)\n"
        "        (HAVE YOU ANY IDEA WHY YOU CAN'T 5))\n"
        "    (= WHAT))\n"
        "\n"
        "(EVERYONE 2\n"
        "    ((0)\n"
        //[1] JW may have added these responses at a later date, and/or the ordering
        //    of the possible responses in the script may have changed.
        //"        (REALLY, EVERYONE)\n"
        //"        (CAN YOU THINK OF ANYONE IN PARTICULAR)\n"
        //"        (WHO, FOR EXAMPLE)\n"
        //"        (YOU ARE THINKING OF A VERY SPECIAL PERSON)\n"
        "        (WHO, MAY I ASK)\n"
        "        (SOMEONE SPECIAL PERHAPS)\n"
        "        (YOU HAVE A PARTICULAR PERSON IN MIND, DON'T YOU)\n"
        "        (WHO DO YOU THINK YOU'RE TALKING ABOUT)))\n"
        "\n"
        "(EVERYBODY 2\n"
        "    (= EVERYONE))\n"
        "\n"
        "(NOBODY 2\n"
        "    (=EVERYONE))\n"
        "\n"
        "(NOONE 2\n"
        "    (=EVERYONE))\n"
        "\n"
        "(ALWAYS 1\n"
        "    ((0)\n"
        "        (CAN YOU THINK OF A SPECIFIC EXAMPLE)\n"
        "        (WHEN)\n"
        "        (WHAT INCIDENT ARE YOU THINKING OF)\n"
        "        (REALLY, ALWAYS)))\n"
        "\n"
        "()\n";

    const exchange weizenbaum_5_march_1965_conversation[] = {

        // --- exact conversation from Weizenbaum's MIT archive dated 5 March 1965 ---

        { "Doctor, I am terribly depressed.",
          "IS IT BECAUSE YOU ARE TERRIBLY DEPRESSED THAT YOU CAME TO ME" },

        { "Actually, my wife suggested I come here.",
          "TELL ME MORE ABOUT YOUR FAMILY" },

        { "I have no children.",
          "YOU SAY YOU HAVE NO CHILDREN" },

        { "I can't resign myself to fatherhood.",
          "HOW DO YOU KNOW YOU CAN'T RESIGN YOURSELF TO FATHERHOOD" },

        { "Well, my wife wants kids but I don't. That's all I can say about it.",
          "WHO ELSE IN YOUR FAMILY WANTS KIDS" },

        { "Everybody is always hinting and bugging me about it.",               //[1]
          "WHO, MAY I ASK" },

        { "My father talks about grandchildren all the time.",
          "YOUR FATHER" },

        { "He pokes his nose into our affairs much too much.",
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "He's always trying to run the house.",
          "CAN YOU THINK OF A SPECIFIC EXAMPLE" },

        { "Apart from the children thing, my father wants me to change jobs.",
          "WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR FATHER" },

        { "Nothing.",                                                           //[2]
          "YOU SAID YOUR WIFE SUGGESTED YOU COME HERE" },

        { "Yes.",
          "YOU SEEM QUITE POSITIVE" },

        { "She said that I should either get help or she would leave me.",
          "CAN YOU ELABORATE ON THAT" },

        { "My wife can't stand dad any longer.",
          "TELL ME MORE ABOUT YOUR FAMILY" },

        { "Mother is dead.",
          "EARLIER YOU SAID YOUR WIFE WANTS KIDS" },

        { "That's right. Can you understand how that bugs me.",
          "YOU BELIEVE I CAN UNDERSTAND HOW THAT BUGS YOU DON'T YOU" },

        { "I can't take it much longer.",
          "HAVE YOU TRIED" },

        { "I'm always patient.",
          "WHEN" },

        { "When she yells at me.",                                              //[3]
          "LETS DISCUSS FURTHER WHY YOUR FATHER TALKS ABOUT GRANDCHILDREN ALL THE TIME" },

        { "He's getting old. I guess he wants to be immortal.",
          "DO YOU SAY YOU GUESS HE WANTS TO BE IMMORTAL FOR SOME SPECIAL REASON" },

        { "He also talks about dying a lot.  Because he is sick, you know.",
          "IS THAT THE REAL REASON" },

        { "Maybe.",                                                             //[4]
          "AND MAYBE NOT" },

        { "I think he needs help more than I do.",
          "THAT'S QUITE INTERESTING" },

        { "I can't help him. I've tried all my life.",
          "PERHAPS YOU COULD HELP HIM NOW" },

        { "What do you mean.",
          "WHY DO YOU ASK" },

        { "I don't understand you.",
          "DON'T YOU REALLY UNDERSTAND I" }, // JW preceded this with a P in the margin

        { "No.",
          "ARE YOU SAYING 'NO' JUST TO BE NEGATIVE" },

        { "Are you suggesting its all my fault.",
          "WHY ARE YOU INTERESTED IN WHETHER I AM SUGGESTING ITS ALL YOUR FAULT OR NOT" },

        { "You are the expert, after all. I have to listen to you.",
          "WHAT MAKES YOU THINK I AM THE EXPERT" },

        { "Or are you a computer.",
          "WOULD YOU PREFER IF I WEREN'T A COMPUTER" },

        { "I don't trust computers. Anyway, no computer could talk as you do.",
          "WHY DON'T YOU TRUST COMPUTERS" },

        { "Because they're hardly human, that's why.",
          "DON'T ANY OTHER REASONS COME TO MIND" },

        // --- end of 5 March 1965 conversation from Weizenbaum's MIT archive ---
    };

    {
        elizascript::script s;
        elizascript::read(script, s);
        elizalogic::eliza eliza(s.rules, s.mem_rule);

        for (const auto & [prompt, response] : weizenbaum_5_march_1965_conversation)
            TEST_EQUAL(eliza.response(prompt), response);
    }


    const exchange weizenbaum_3_march_1965_conversation[] = {

        /* A page of printer output from the Edmund Berkeley Papers in the
           archives of the Charles Babbage Institute (CBI 50 Box 47 Folder 35)
           via a blogpost by Rebecca Roach, Associate Professor of
           Contemporary Literature, University of Birmingham, UK.
           https://sites.google.com/view/elizaarchaeology/blog/7-guest-post-berkeley-and-weizenbaum

           The page is stamped: MAR 3 1965

           There is a handwritten label:  <-- JOE WEIZENBAUM
           (Presumably meaning received from Joe Weizenbaum?)

           The text begins:
                R EBUT
                W 1138.0
           (I think R EBUT is the user asking to run the program called EBUT and W 1138.0
           is the CTSS reply meaning it started waiting for the program to load at 11:38:00.)

           This is followed by the following exchanges. */

        { "I AM AFRAID I AM GOING TO DIE SOON.",
          "IS IT BECAUSE YOU ARE AFRAID YOU ARE GOING TO DIE SOON THAT YOU CAME TO ME" },

        { "YES",
          "YOU SEEM QUITE POSITIVE" },

        { "YES",
          "YOU ARE SURE" },

        { "MY DREAMS REMIND ME THAT I SHALL DIE BEFORE THREE MORE YEARS GO BY",
          "YOUR DREAMS REMIND YOU THAT YOU SHALL DIE BEFORE THREE MORE YEARS GO BY" },

        { "AN D I THINK THAT MY PREMONITIONS WILL COME TRUE",
          "YOU SAY AN D YOU THINK THAT YOUR PREMONITIONS WILL COME TRUE" },

        { "YES",
          "I SEE" },

        { "CAN YOU HELP ME",
          "YOU BELIEVE I CAN HELP YOU DON'T YOU" },

        { "YES",
          "I UNDERSTAND" },

        { "CAN YOU HELP ME",
          "YOU WANT ME TO BE ABLE TO HELP YOU" },

        { "YES, I WOULD LIKE YOU TO USGGEST SOMETING FOR ME TO DO OR THINK ABOUT",
          "YOU SEEM QUITE POSITIVE" },

        { "I DON'T KNOW WHAT TO BELIEVE.",
          "DON'T YOU REALLY KNOW WHAT TO BELIEVE" },

        { "WHAT CAN MAN BELIEVE IN IF NOT LIFE ITSELF",
          "DO YOU THINK ITS LIKELY THAT NOT LIFE ITSELF" },

        { "THAT'S EXEACTLY THE POINT. I AM DYING. YOU ARE PHILOSOPHISING.",
          "HOW LONG HAVE YOU BEEN DYING" },

        { "SINCE I WAS BORN.",
          "CAN YOU ELABORATE ON THAT" },

        { "I HAVE ALWAYS HAD A FEAR OF DEATH.  I DON'T THINK ITS NORMAL.",
          "CAN YOU THINK OF A SPECIFIC EXAMPLE" },

        { "MY DREAMS ARE RICH WITH EXAMPLES. I TOLD YOU THAT ALREADY",
          "WHY DO YOU SAY YOUR DREAMS AM RICH WITH EXAMPLES" },

        // At this point in the conversation Weizenbaum enters '+', which
        // invokes the CHANGE function. (CHANGE is present in the MIT archive
        // ELIZA source code but not described in the CACM ELIZA paper.)
        // ELIZA responds PLEASE INSTRUCT ME and Weizenbaum issues the 
        // TYPE ALWAYS and TYPE I commands, to view the transformation rules
        // associated with ALWAYS and I, followed by the START command to
        // resume the conversation...

        { "I AM TESTING",
          "DO YOU BELIEVE IT NORMAL TO BE TESTING" },

        { "TODAY I HATE YOU DESPERATELY",
          "PERHAPS IN YOUR FANTASY WE HATE EACH OTHER" },

        { "I HATE AND LOVE YOU AT THE SAME TIME",
          "DO YOU WISH TO HATE AND LOVE ME" },

        // end of conversation
    };


    {
        elizascript::script s;
        elizascript::read(script, s);
        elizalogic::eliza eliza(s.rules, s.mem_rule);

        for (const auto & [prompt, response] : weizenbaum_3_march_1965_conversation)
            TEST_EQUAL(eliza.response(prompt), response);
    }
}


DEF_TEST_FUNC(test_weizenbaum_july_1977_conversation)
{
    const exchange weizenbaum_july_1977_conversation[] = {

        /*  The Therapy Game

            "Here is part of the printout of a dialogue between patient and computer
             on the DOCTOR program of a large commercial time-sharing company in
             New York. A careful reading, says Joseph Weizenbaum, the program's
             originator, shows the computer/therapist is not really "intelligent"
             but merely following preprogrammed language rules."
            --Uncredited, but appearing interspersed with the essay...

            THE LAST DREAM
            by Joseph Weizenbaum
            Page 34 of Across the Board: The Conference Board Magazine Vol. XIV No. 7
            JULY 1977
        */

        //"HOW DO YOU DO. PLEASE STATE YOUR PROBLEM"

        { "MY MOTHER MADE ME COME HERE. I DON'T KNOW WHAT MY PROBLEM IS.",
          "TELL ME MORE ABOUT YOUR FAMILY" },

        { "I HAVE TWO OLDER BROTHERS",
          "YOU SAY YOU HAVE TWO OLDER BROTHERS" },

        { "AND A LITTLE SISTER.  I LIKE HER A LOT",
          "CAN YOU ELABORATE ON THAT" },

        { "YES. I FEEL CLOSE TO MY SISTER, BUT NOT TO MY PARENTS",
          "YOU SEEM QUITE POSITIVE" },

        { "I AM.",
          "IS IT BECAUSE YOU ARE THAT YOU CAME TO ME" },

        { "NO. IT'S BECAUSE I'M UNHAPPY.",
          "ARE YOU SAYING 'NO' JUST TO BE NEGATIVE" },

        { "NO. BECAUSE IT'S TRUE.",
          "YOU ARE BEING A BIT NEGATIVE" },

        { "I ALWAYS AM",
          "CAN YOU THINK OF A SPECIFIC EXAMPLE" },

        { "YES. YESTERDAY I DOUBTED WHETHER I SHOULD COME HERE",
          "YOU ARE SURE" },

        { "YES. I WAS SCARED",
          "I SEE" },

        { "I AM SCARED OF DOCTORS",
          "HOW LONG HAVE YOU BEEN SCARED OF DOCTORS" },

        { "FOREVER. AND I AM SCARED OF MACHINES TOO",
          "DO COMPUTERS WORRY YOU" },

        { "YES. I DON'T UNDERSTAND THEM",
          "I UNDERSTAND" },

        { "HOW CAN YOU?",
          "WHY DO YOU ASK" },

        { "BECAUSE I DON'T THINK YOU CAN UNDERSTAND ME OR HELP ME",
          "IS THAT THE REAL REASON" },

        { "YES.",
          "YOU SEEM QUITE POSITIVE" },

        { "I AM RIGHT NOW. I DON'T ALWAYS  FEEL THIS WAY, THOUGH.",
          "DO YOU BELIEVE IT NORMAL TO BE RIGHT NOW" },

        { "I'M NOT SURE I KNOW WHASTNORMAL IS",
          "DO YOU ENJOY BEING NOT SURE YOU KNOW WHASTNORMAL IS" },

        { "THIS IS SILLY",
          //"LETS DISCUSS FURTHER WHY YOUR MOTHER MADE YOU COME HERE"
          //  - is not what we get. Why?
          // Given every other response is correct, it seems quite likely that
          // Weizenbaum is using the 1966 CACM ELIZA and script for this 1977
          // conversation. So if the MEMORY rule is as in the CACM script,
          // some part of the mechanism used to select of one of the four
          // MEMORY transformations must be different. For example, the SLIP
          // hash algorithm, or the character encoding. Likely we'll never know.
          "DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR MOTHER MADE YOU COME HERE" },

        { "YOU CHANGED THE SUBJECT. WHY?",
          "WE WERE DISCUSSING YOU - NOT ME" },

        { "OKAY. I GUESS YOU'RE RIGHT. MY MOTHER IS SO PUSHY--LIKE YOU.",
          "DO YOU SAY YOU GUESS I'M RIGHT FOR SOME SPECIAL REASON" },

        { "YES, YOU'RE THE DOCTOR,YOU SHOULD KNOW",
          "YOU ARE SURE" },

        { "OF COURSE. DOCTORS ARE TRAINED, THEY SHOULD UNDERSTAND",
          "DID YOU THINK THEY MIGHT NOT BE TRAINED" },

        { "NOL,I KNOW THEY'RE TRAINED. BUT I'M NT SURE YOU WILL LIKE ME",
          "THAT'S QUITE INTERESTING" },

        { "MOST PEOPLE DON'T LIKE ME",
          "I AM NOT SURE I UNDERSTAND YOU FULLY" },

        { "I AM NOT POPULAR",
          "IS IT BECAUSE YOU ARE NOT POPULAR THAT YOU CAME TO ME" },

        { "YES. CAN YOU HELP ME?",
          "I SEE" },

        { "I HAVE TO GO NOW",
          "YOU SAY YOU HAVE TO GO NOW" },

        { "YES. MY TIME IS UP",
          "I UNDERSTAND" },

        { "GOOD BYE. SEE YOU NEXT WEEK.",
          "OH, I NEXT WEEK" },

        // end of conversation between another definitely real patient and the computer
    };

    elizascript::script s;
    elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    for (const auto & [prompt, response] : weizenbaum_july_1977_conversation)
        TEST_EQUAL(eliza.response(prompt), response);
}


DEF_TEST_FUNC(test_michie_1968_convo)
{
    const char * weizenbaum_tape_100_1965_script =

    /*  Transcript of an ELIZA script printed in a listing following the ELIZA
        source code in MIT archive document 02-000311051.pdf. The listing was
        found in a folder titled COMPUTER CONVERSATIONS 1965 and has the header

            "PRINT,T0109,2531,.TAPE.,100      T0109 2531    1748.8     03/06"

        The date the listing was printed is therefore assumed to be 6 March 1965.

        This is a verbatim transcript except for whitespace, which has been
        changed for readability. */

        "(HOW DO YOU DO.  I AM THE DOCTOR.  PLEASE SIT DOWN AT THE TYPEWRITER AND TELL ME YOUR PROBLEM.)\n"
        "\n"
        "(IF 3\n"
        "    ((0 IF 0)\n"
        "        (DO YOU THINK ITS LIKELY THAT 3)\n"
        "        (DO YOU WISH THAT 3)\n"
        "        (WHAT DO YOU THINK ABOUT 3)\n"
        "        (REALLY, 2 3)))\n"
        "\n"
        "(HOW\n"
        "    (=WHAT))\n"
        "\n"
        "(WHEN\n"
        "    (=WHAT))\n"
        "\n"
        "(MEMORY MY\n"
        "    (0 YOUR 0 = LETS DISCUSS FURTHER WHY YOUR 3)\n"
        "    (0 YOUR 0 = EARLIER YOU SAID YOUR 3)\n"
        "    (0 YOUR 0 = BUT YOUR 3)\n"
        "    (0 YOUR 0 = DOES THAT HAVE ANYTHING TO DO WITH THE FACT THAT YOUR 3))\n"
        "\n"
        "(NONE\n"
        "    ((0)\n"
        "        (I AM NOT SURE I UNDERSTAND YOU FULLY)\n"
        "        (PLEASE GO ON)\n"
        "        (WHAT DOES THAT SUGGEST TO YOU)\n"
        "        (DO YOU FEEL STRONGLY ABOUT DISCUSSING SUCH THINGS)))\n"
        "\n"
        "(PERHAPS\n"
        "    ((0)\n"
        "        (YOU DON'T SEEM QUITE CERTAIN)\n"
        "        (WHY THE UNCERTAIN TONE)\n"
        "        (CAN'T YOU BE MORE POSITIVE)\n"
        "        (YOU AREN'T SURE)\n"
        "        (DON'T YOU KNOW)))\n"
        "\n"
        "(MAYBE\n"
        "    (=PERHAPS))\n"
        "\n"
        "(AM = ARE\n"
        "    ((0 ARE YOU 0)\n"
        "        (DO YOU BELIEVE YOU ARE 4)\n"
        "        (WOULD YOU WANT TO BE 4)\n"
        "        (YOU WISH I WOULD TELL YOU YOU ARE 4)\n"
        "        (WHAT WOULD IT MEAN IF YOU WERE 4))\n"
        "    ((0)\n"
        "        (WHY DO YOU SAY 'AM')\n"
        "        (I DON'T UNDERSTAND THAT)))\n"
        "\n"
        "(ARE = AM\n"
        "    ((0 AM I 0)\n"
        "        (WHY ARE YOU INTERESTED IN WHETHER I AM 4 OR NOT)\n"
        "        (WOULD YOU PREFER IF I WEREN'T 4)\n"
        "        (PERHAPS I AM 4 IN YOUR FANTASIES)\n"
        "        (DO YOU SOMETIMES THINK I AM 4))\n"
        "    ((0 AM 0)\n"
        "        (DID YOU THINK THEY MIGHT NOT BE 3)\n"
        "        (WOULD YOU LIKE IT IF THEY WERE NOT 3)\n"
        "        (WHAT IF THEY WERE NOT 3)\n"
        "        (POSSIBLY THEY ARE 3)))\n"
        "\n"
        "(YOUR = MY\n"
        "    ((0 MY 0)\n"
        "        (WHY ARE YOU CONCERNED OVER MY 3)\n"
        "        (WHAT ABOUT YOUR OWN 3)\n"
        "        (ARE YOU WORRIED ABOUT SOMEONE ELSES 3)\n"
        "        (REALLY, MY 3)))\n"
        "\n"
        "(WAS = WERE)\n"
        "(WERE = WAS)\n"
        "(ME = YOU)\n"
        "(YOU'RE = I'M)\n"
        "(I'M = YOU'RE)\n"
        "(MYSELF = YOURSELF)\n"
        "(YOURSELF = MYSELF)\n"
        "\n"
        "(MOTHER DLIST(/NOUN FAMILY))\n"
        "(FATHER DLIST(/NOUN FAMILY))\n"
        "(SISTER DLIST(/FAMILY))\n"
        "(BROTHER DLIST(/FAMILY))\n"
        "(WIFE DLIST(/FAMILY))\n"
        "(CHILDREN DLIST(/FAMILY))\n"
        "\n"
        "(I = YOU\n"
        "    ((0 YOU ARE 0 I 0)\n"
        "        (PERHAPS YOU ARE 4 SOMEONE ELSE)\n"
        "        (ARE YOU 4 ANYONE)\n"
        "        (ARE YOU 4 ANYONE IN YOUR FAMILY)\n"
        "        (PERHAPS YOU WISH I WERE 4 YOU 6))\n"
        "    ((0 YOU ARE 0)\n"
        "        (IS IT BECAUSE YOU ARE 4 THAT YOU CAME TO ME)\n"
        "        (HOW LONG HAVE YOU BEEN 4)\n"
        "        (DO YOU BELIEVE IT NORMAL TO BE 4)\n"
        "        (DO YOU ENJOY BEING 4))\n"
        "    ((0 YOU CAN'T 0)\n"
        "        (HOW DO YOU KNOW YOU CAN'T 4)\n"
        "        (HAVE YOU TRIED)\n"
        "        (PERHAPS YOU COULD 4 NOW)\n"
        "        (DO YOU REALLY WANT TO BE ABLE TO 4))\n"
        "    ((0 YOU DON'T 0)\n"
        "        (DON'T YOU REALLY 4)\n"
        "        (WHY DON'T YOU 4)\n"
        "        (DO YOU WISH TO BE ABLE TO 4)\n"
        "        (DOES THAT TROUBLE YOU))\n"
        "    ((0 YOU FEEL 0)\n"
        "        (TELL ME MORE ABOUT SUCH FEELINGS)\n"
        "        (DO YOU OFTEN FEEL 4)\n"
        "        (DO YOU ENJOY FEELING 4)\n"
        "        (OF WHAT DOES FEELING 4 REMIND YOU))\n"
        "    ((0 YOU 0 I 0)\n"
        "        (PERHAPS IN YOUR FANTASY WE 3 EACH OTHER)\n"
        "        (DO YOU WISH TO 3 ME)\n"
        "        (YOU SEEM TO NEED TO 3 ME)\n"
        "        (DO YOU 3 ANYONE ELSE))\n"
        "    ((0)\n"
        "        (YOU SAY 1)\n"
        "        (CAN YOU ELABORATE ON THAT)\n"
        "        (DO YOU SAY 1 FOR SOME SPECIAL REASON)\n"
        "        (THAT'S QUITE INTERESTING)))\n"
        "\n"
        "(YOU = I\n"
        "    ((0 I 0 YOU 0)\n"
        "        (WHY DO YOU THINK I 3 YOU)\n"
        "        (DID YOUR PARENTS 3 YOU))\n"
        "    ((0 I AM 0)\n"
        "        (WHAT MAKES YOU THINK I AM 4)\n"
        "        (DOES IT PLEASE YOU TO BELIEVE I AM 4)\n"
        "        (DO YOU SOMETIMES WISH YOU WERE 4)\n"
        "        (PERHAPS YOU WOULD LIKE TO BE 4))\n"
        "    ((0 I 0)\n"
        "        (WE WERE DISCUSSING YOU - NOT ME)\n"
        "        (OH, I 3)\n"
        "        (YOU'RE NOT REALLY TALKING ABOUT ME - ARE YOU)\n"
        "        (WHAT ARE YOUR FEELINGS NOW)))\n"
        "\n"
        "(YES\n"
        "    ((0)\n"
        "        (YOU SEEM QUITE POSITIVE)\n"
        "        (YOU ARE SURE)\n"
        "        (I SEE)\n"
        "        (I UNDERSTAND)))\n"
        "\n"
        "(NO\n"
        "    ((0)\n"
        "        (ARE YOU SAYING 'NO' JUST TO BE NEGATIVE)\n"
        "        (YOU ARE BEING A BIT NEGATIVE)\n"
        "        (WHY NOT)\n"
        "        (WHY 'NO')))\n"
        "\n"
        "(MY = YOUR\n"
        "    ((0 YOUR 0 (/FAMILY) 0)\n"
        "        (TELL ME MORE ABOUT YOUR FAMILY)\n"
        "        (WHO ELSE IN YOUR FAMILY 5)\n"
        "        (YOUR 4)\n"
        "        (WHAT ELSE COMES TO MIND WHEN YOU THINK OF YOUR 4))\n"
        "    ((0 YOUR 0)\n"
        "        (YOUR 3)\n"
        "        (WHY DO YOU SAY YOUR 3)\n"
        "        (DOES THAT SUGGEST ANYTHING ELSE WHICH BELONGS TO YOU)\n"
        "        (IS IT IMPORTANT TO YOU THAT 2 3)))\n"
        "\n"
        "(CAN\n"
        "    ((0 CAN I 0)\n"
        "        (YOU BELIEVE I CAN 4 DON'T YOU)\n"
        "        (YOU WANT ME TO BE ABLE TO 4)\n"
        "        (PERHAPS YOU WOULD LIKE TO BE ABLE TO 4 YOURSELF))\n"
        "    ((0 CAN YOU 0)\n"
        "        (WHETHER OR NOT YOU CAN 4 DEPENDS ON YOU MORE THAN ON ME)\n"
        "        (DO YOU WANT TO BE ABLE TO 4)\n"
        "        (PERHAPS YOU DON'T WANT TO 4)))\n"
        "\n"
        "(WHAT\n"
        "    ((0)\n"
        "        (WHY DO YOU ASK)\n"
        "        (DOES THAT QUESTION INTEREST YOU)\n"
        "        (WHAT IS IT YOU REALLY WANT TO KNOW)\n"
        "        (ARE SUCH QUESTIONS MUCH ON YOUR MIND)\n"
        "        (WHAT ANSWER WOULD PLEASE YOU MOST)\n"
        "        (WHAT DO YOU THINK)\n"
        "        (WHAT COMES TO YOUR MIND WHEN YOU ASK THAT)\n"
        "        (HAVE YOU ASKED SUCH QUESTIONS BEFORE)\n"
        "        (HAVE YOU ASKED ANYONE ELSE)))\n"
        "\n"
        "(BECAUSE\n"
        "    ((0)\n"
        "        (IS THAT THE REAL REASON)\n"
        "        (DON'T ANY OTHER REASONS COME TO MIND)\n"
        "        (DOES THAT REASON SEEM TO EXPLAIN ANYTHING ELSE)\n"
        "        (WHAT OTHER REASONS MIGHT THERE BE)))\n"
        "\n"
        "(WHY\n"
        "    ((0 WHY DON'T I 0)\n"
        "        (DO YOU BELIEVE I DON'T 5)\n"
        "        (PERHAPS I WILL 5 IN GOOD TIME)\n"
        "        (SHOULD YOU 5 YOURSELF)\n"
        "        (YOU WANT ME TO 5))\n"
        "    ((0 WHY CAN'T YOU 0)\n"
        "        (DO YOU THINK YOU SHOULD BE ABLE TO 5)\n"
        "        (DO YOU WANT TO BE ABLE TO 5)\n"
        "        (DO YOU BELIEVE THIS WILL HELP YOU TO 5)\n"
        "        (HAVE YOU ANY IDEA WHY YOU CAN'T 5))\n"
        "    (= WHAT))\n"
        "\n"
        "(EVERYONE 2\n"
        "    ((0)\n"
        "        (REALLY, EVERYONE)\n"
        "        (CAN YOU THINK OF ANYONE IN PARTICULAR)\n"
        "        (WHO, FOR EXAMPLE)\n"
        "        (YOU ARE THINKING OF A VERY SPECIAL PERSON)\n"
        "        (WHO, MAY I ASK)\n"
        "        (SOMEONE SPECIAL PERHAPS)\n"
        "        (YOU HAVE A PARTICULAR PERSON IN MIND, DON'T YOU)\n"
        "        (WHO DO YOU THINK YOU'RE TALKING ABOUT)))\n"
        "\n"
        "(EVERYBODY 2\n"
        "    (= EVERYONE))\n"
        "\n"
        "(NOBODY 2\n"
        "    (=EVERYONE))\n"
        "\n"
        "(NOONE 2\n"
        "    (=EVERYONE))\n"
        "\n"
        "(ALWAYS 1\n"
        "    ((0)\n"
        "        (CAN YOU THINK OF A SPECIFIC EXAMPLE)\n"
        "        (WHEN)\n"
        "        (WHAT INCIDENT ARE YOU THINKING OF)\n"
        "        (REALLY, ALWAYS)))\n"
        "\n"
        "()\n";



    const exchange michie_computer_servant_or_master_1968_conversation[] = {

        /* An article titled "Computer--servant or master" by Donald Michie
           on page 191 of the 1971 book Cybernetics, Art and Ideas edited by
           Jasia Reichardt.

           https://archive.org/details/cyberneticsartid0000reic
           (accessed 17 August 2026)
           https://monoskop.org/images/7/77/Reichardt_Jasia_ed_Cybernetics_Art_and_Ideas_1971.pdf
           (accessed 19 August 2026)

           "This article first appeared in Spectrum no 45, 1968."

           Professor Michie tells us that

                "[...] Turing's test in its original form has been refuted
                by an ingenious conversational computer program called DOCTOR
                written by Joe Weizenbaum of Massachusetts Institute of
                Technology. I reproduce below a fragment of an actual
                conversation with DOCTOR."

           I do not know why a distinguished professor of machine intelligence
           would believe that ELIZA had been subjected to Turing's test and
           found to be indistinguishable from a human. He says

                "Its success as measured by Turing's test is impressive. Patients in
                Massachusetts General Infirmary were allowed to converse
                with the program, after being warned that a computer, not a
                doctor, was at the other end of the line. Sixty per cent of
                them subsequently rejected this information and insisted that
                they had been in communication with a flesh-and-blood
                doctor-'No machine could understand me that well', was a
                typical reaction."

           This is not how Turing's test works. Also, the experiment referred to
           is presumably the 1966 Project MAC study by McGuire, Lorch and Quarton
           titled "MAN-MACHINE NATURAL LANGUAGE EXCHANGES BASED ON SELECTED FEATURES
           OF UNRESTRICTED INPUT-II. THE USE OF THE TIME-SHARED COMPUTER AS A
           RESEARCH TOOL IN STUDYING DYADIC COMMUNICATION." This was not a Turing
           test.

           We don't have the ELIZA script that was used, but weizenbaum_tape_100_1965_script
           can easily reproduce the conversation if you assume that there are exchanges
           that have been edited out. */


        // --- beginning of response alignment ---
        // Presumably there were exchanges with ELIZA that are not shown
        // in the quoted conversation. These exchanges change the internal
        // response counters. Here we recreate the state of those counters
        // by simply invoking the particular responses sufficient times.

        { "i",
          "YOU SAY YOU" },
        { "i am",
          "IS IT BECAUSE YOU ARE THAT YOU CAME TO ME" },
        { "i am",
          "HOW LONG HAVE YOU BEEN" },
        { "yes",
          "YOU SEEM QUITE POSITIVE" },
        { "yes",
          "YOU ARE SURE" },
        { "yes",
          "I SEE" },
        { "i feel",
          "TELL ME MORE ABOUT SUCH FEELINGS" },
        { "no",
          "ARE YOU SAYING 'NO' JUST TO BE NEGATIVE" },
        { "no",
          "YOU ARE BEING A BIT NEGATIVE" },
        { "because",
          "IS THAT THE REAL REASON" },
        { "because",
          "DON'T ANY OTHER REASONS COME TO MIND" },
        { "because",
          "DOES THAT REASON SEEM TO EXPLAIN ANYTHING ELSE" },

        // --- end of response alignment ---



        // --- beginning of the conversation quoted in the Donald Michie article ---

        // "How do you do. I am the DOCTOR. Please sit down at the
        // typewriter and tell me your problem."
        // This corresponds closely with the opening message in the weizenbaum_tape_100_1965_script:
        // (HOW DO YOU DO.  I AM THE DOCTOR.  PLEASE SIT DOWN AT THE TYPEWRITER AND TELL ME YOUR PROBLEM.)

        { "I wish I had my baggage.",
        //"Can you elaborate on that?"
          "CAN YOU ELABORATE ON THAT" },

        { "I am not quite clear as to what sort of elaboration is wanted.",
        //"Do you believe it normal to be not quite clear as to what sort of elaboration is wanted?"
          "DO YOU BELIEVE IT NORMAL TO BE NOT QUITE CLEAR AS TO WHAT SORT OF ELABORATION IS WANTED" },

        { "Yes, quite normal.",
        //"I understand."
          "I UNDERSTAND" },

        { "I have lost my baggage.",
        //"You say you have lost your baggage."
          "DO YOU SAY YOU HAVE LOST YOUR BAGGAGE FOR SOME SPECIAL REASON" }, // see [1] below

        { "I feel lost without it.",
        //"Do you often feel lost without it?"
          "DO YOU OFTEN FEEL LOST WITHOUT IT" },

        { "No, this is the first time.",
        //"Why not?"
          "WHY NOT" },

        { "Because I normally do not lose my things.",
        //"What other reasons might there be?"
          "WHAT OTHER REASONS MIGHT THERE BE" },

        { "My mother trained me not to lose things.",
        //"Tell me more about your family."
          "TELL ME MORE ABOUT YOUR FAMILY" },

        { "I have lost my baggage.",
        //"Did your parents ever lose you?"
          "THAT'S QUITE INTERESTING" }, // see [2] below

        // --- end of the quoted conversation ---



        // [1]
        // With this script the input
        //      "I have lost my baggage"
        // can produce the response
        //      "You say you have lost your baggage"
        // if the alignment is correct, as it is now
        { "I have lost my baggage.",
          "YOU SAY YOU HAVE LOST YOUR BAGGAGE" },
        // I assume the conversation was edited.


        // [2]
        // On the other hand, with this script the input
        //      "I have lost my baggage"
        // will never produce the response
        //      "Did your parents ever lose you?"
        // from 1966 ELIZA. However, the script does
        // have a rule that can produce such a response
        //      (DID YOUR PARENTS 3 YOU)
        // For example,
        { "did you ever lose me",
          "WHY DO YOU THINK I EVER LOSE YOU" },
        { "did you ever lose me",
          "DID YOUR PARENTS EVER LOSE YOU" },
        // Either the conversation was edited for publication
        // in a way that misrepresents a true experience of
        // talking to ELIZA, or weizenbaum_tape_100_1965_script
        // was not the script used, or perhaps both.
    };

    elizascript::script s;
    elizascript::read(weizenbaum_tape_100_1965_script, s);
    elizalogic::eliza eliza(s.rules, s.mem_rule);
    for (const auto & [prompt, response] : michie_computer_servant_or_master_1968_conversation)
        TEST_EQUAL(eliza.response(prompt), response);
}


}//namespace elizatest



void sleep_ms(long ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
};


// write given s to std::cout, followed by newline
void writeln(const std::string & s)
{
    /* For fun, output given s at 14 characters per second,
       the speed of an IBM 2741 teletypewriter from 1965.
       In an interview with Pamela McCorduck, recorded
       on 6 March 1975, Weizenbaum talks of the terminal
       he had in his home:

       "Then I came to MIT in '63 and the next spectacular
       thing was of course ELIZA. And the history of that
       is interesting too. Soon after I came here, very soon -
       like within a couple of months I think - I was given
       a console, a computer console, at home. I lived in
       Concord - still do. It was at the time a 2741 tied
       to a 7094 CTSS system here."

       See the Carnegie Mellon University archives file
       mccorduck_weizenbaum_1975_03_06_001_a_access.mp3
       at 17:30. */

    const long cps = 14; // the IBM 2741 printed at ~14.1 cps

    for (const auto c : s) {
        std::cout << c << std::flush;
        sleep_ms(1000/cps);
    }

    std::cout << std::endl;
}


#if defined(_WIN32)
const std::string option_escape("/");
#else
const std::string option_escape("--");
#endif


bool is_option(const std::string & s)
{
    return s.compare(0, option_escape.size(), option_escape) == 0;
}


std::string as_option(const std::string & o)
{
    return option_escape + o;
}


std::string pad(std::string s)
{
    const size_t width = 16;
    if (s.size() < width)
        s += std::string(width - s.size(), ' ');
    return s;
}


bool parse_cmdline(
    int argc, const char * argv[],
    bool & showscript,
    bool & nobanner,
    bool & quick,
    bool & help,
    bool & port,
    std::string & port_name,
    std::string & script_filename)
{
#ifndef SUPPORT_SERIAL_IO
    (void)port_name; // avoid "unreferenced formal parameter" warning
#endif
    showscript = nobanner = help = port = false;
    quick = true;
    script_filename.clear();
    for (int i = 1; i < argc; ++i) {
        if (is_option(argv[i])) {
            if (as_option("help") == argv[i])
                help = true;
            else if (as_option("showscript") == argv[i])
                showscript = true;
            else if (as_option("nobanner") == argv[i])
                nobanner = true;
            else if (as_option("quick") == argv[i])
                quick = true;
            else if (as_option("slow") == argv[i])
                quick = false;
#ifdef SUPPORT_SERIAL_IO
            else if (as_option("port") == argv[i]) {
                ++i;
                if (i == argc)
                    return false;
                port = true;
                port_name = argv[i];
            }
#endif
            else
                return false;
        }
        else if (script_filename.empty())
            script_filename = argv[i];
        else
            return false;
    }
    return true;
}




int main(int argc, const char * argv[])
{
    try {
        bool showscript, nobanner, quick, help, port, traceauto = false;
        std::string port_name, script_filename;
        const std::string introduction_help{
           "By default, ELIZA is configured with Joseph Weizenbaum's 1966 DOCTOR script.\n"
           "Type about your feelings and thoughts; make the sort of statements you might\n"
           "make to a psychiatrist in an initial psychiatric interview. When you wish a\n"
           "reply to what you have said, press the Enter button. We believe the reply you\n"
           "receive will be exactly the same as the original 1966 ELIZA/DOCTOR would have\n"
           "made.\n"
           "\n"
           "You can replace the DOCTOR script with your own by specifying your script\n"
           "filename on the command line.\n"
           "\n"
           "Commands have been added to this implementation that were not part of the\n"
           "original ELIZA. All of these commands begin with an asterisk. Type the\n"
           "command and then press the Enter button. The 'trace' referred to shows how\n"
           "ELIZA produced its reply and is best understood in conjunction with\n"
           "Weizenbaum's January 1966 Communications of the Association for Computing\n"
           "Machinery paper. The commands are:\n"
        };
        const std::string command_help{
           "  <blank line>    quit\n"
           "  *               print trace of most recent exchange\n"
           "  **              print the transformation rules used in the most recent reply\n"
           "  *cacm           replay conversation from Weizenbaum's Jan 1966 CACM paper\n"
           "  *help           show this list of commands\n"
           "  *key            show all keywords in the current script (with precedence)\n"
           "  *key KEYWORD    show the transformation rule for the given KEYWORD\n"
           "  *maxtran        show the current maximum number of transformations allowed\n"
           "  *maxtran N      set the maximum number of transformations (default "
                              + std::to_string(elizalogic::eliza::default_transformation_limit)
                              + "),\n"
           "                  0 means no limit (for limiting Turing machine operation)\n"
           "  *traceoff       turn off tracing\n"
           "  *traceon        turn on tracing; enter '*' after any exchange to see trace\n"
           "  *traceauto      turn on tracing; trace shown after every exchange\n"
           "  *tracepre       show input sentence prior to applying transformation\n"
           "                  (for watching the operation of Turing machines)\n"
        };


        if (!parse_cmdline(argc, argv, showscript, nobanner, quick, help, port, port_name, script_filename) or help) {
            (help ? std::cout : std::cerr)
                << "Usage: ELIZA [options] [<filename>]\n"
                << "\n"
                << "  " << pad(as_option("help"))       << "show command line options and general help\n"
                << "  " << pad(as_option("nobanner"))   << "don't display startup banner\n"
#ifdef SUPPORT_SERIAL_IO
#if defined(_WIN32)
                << "  " << pad(as_option("port COMn"))  << "use serial port COMn (e.g. COM2)\n"
#else
                << "  " << pad(as_option("port DEV"))   << "use serial port DEV (e.g. /dev/cu.PL2303G-USBtoUART10)\n"
#endif
#endif
                << "  " << pad(as_option("quick"))      << "print at full speed (default)\n"
                << "  " << pad(as_option("showscript")) << "print Weizenbaum's 1966 DOCTOR script\n"
                << "  " << pad("")                      << "e.g. ELIZA " << as_option("showscript") << " > script.txt\n"
                << "  " << pad(as_option("slow"))       << "print at IBM 2741 TTY speed (14 characters per second)\n"
                << "  " << pad("<filename>")            << "use named script file (UTF-8 encoded) instead of built-in\n"
                << "  " << pad("")                      << "DOCTOR script e.g. ELIZA script.txt\n";

            if (help) {
                std::cout
                    << "\n"
                    << introduction_help
                    << "\n"
                    << command_help;

                return EXIT_SUCCESS;
            }

            return EXIT_FAILURE;
        }

        if (showscript) {
            // just output Weizenbaum's DOCTOR script
            std::cout << elizascript::CACM_1966_01_DOCTOR_script;
            return EXIT_SUCCESS;
        }

        if (!nobanner) {
            std::cout
                << "-----------------------------------------------------------------\n"
                << "      ELIZA -- A Computer Program for the Study of Natural\n"
                << "         Language Communication Between Man and Machine\n"
                << "DOCTOR script (c) 1966 Association for Computing Machinery, Inc.\n"
                << " ELIZA implementation (v1.00) by Anthony Hay, 2020-26  (CC0 1.0)\n"
                << "-----------------------------------------------------------------\n"
                << "Use command line option '" << as_option("help") << "' for usage information.\n"
                << "Type *help and press the Enter key to see a list of commands.\n";
        }

        RUN_TESTS(); // run all the tests defined with DEF_TEST_FUNC

        elizascript::script eliza_script;
        if (script_filename.empty()) {
            // use default 'internal' 1966 CACM published script
            if (!nobanner)
                std::cout << "No script filename given; using built-in 1966 DOCTOR script.\n";
            elizascript::read(elizascript::CACM_1966_01_DOCTOR_script, eliza_script);
        }
        else {
            // use the named script file
            std::ifstream script_file(script_filename);
            if (!script_file.is_open()) {
                std::cerr << argv[0] << ": failed to open script file '"
                          << script_filename << "'\n";
                return EXIT_FAILURE;
            }
            if (!nobanner)
                std::cout << "Using script file '" << script_filename << "'\n\n\n";
            elizascript::read<std::ifstream>(script_file, eliza_script);
        }

        if (!nobanner)
            std::cout << "Enter a blank line to quit.\n\n\n";


        elizalogic::null_tracer notrace;
        elizalogic::string_tracer trace;
        elizalogic::pre_tracer pretrace;

        elizalogic::eliza eliza(eliza_script.rules, eliza_script.mem_rule);
        eliza.set_tracer(&trace);

#ifdef SUPPORT_SERIAL_IO
        serial_io serial_port;
        if (port) {
            if (serial_port.open(port_name, "")) {
                std::cout
                    << "Switching to serial port "
                    << port_name << '\n';
            }
            else {
                std::cerr << serial_port.last_error_text() << '\n';
                return EXIT_FAILURE;
            }
        }
        auto print = [&](const std::string & s) {
            if (port) {
                serial_port.write(s);
                serial_port.write("\r\n");
            }
            else if (quick)
                std::cout << s << std::endl;
            else
                writeln(s);
        };
        auto input = [&](std::string & s) {
            if (port)
                s = serial_port.getline();
            else
                std::getline(std::cin, s);
        };
#else
        (void)port_name; // avoid "unreferenced formal parameter" warning
        auto print = [&](const std::string & s) {
            if (quick)
                std::cout << s << std::endl;
            else
                writeln(s);
        };
        auto input = [&](std::string & s) {
            std::getline(std::cin, s);
        };
#endif

        print(join(eliza_script.hello_message));

        for (int cacm_index = -1;;) {
            std::string userinput;

            print("");
            input(userinput);

            if (userinput.empty()) {
                if (cacm_index >= 0) {
                    userinput = elizatest::weizenbaum_1966_cacm_conversation[cacm_index++].prompt;
                    print(userinput);
                }
                else
                    break;
            }
            if (userinput[0] == '*') {
                const stringlist cmd_line{ split(to_upper(userinput)) };
                const std::string command{ cmd_line[0] };
                if (command == "*") {
                    std::cout << trace.text();
                }
                else if (command == "**") {
                    std::cout << trace.script();
                }
                else if (command == "*HELP") {
                    std::cout
                        << introduction_help
                        << "\n"
                        << command_help;
                }
                else if (command == "*TRACEON") {
                    eliza.set_tracer(&trace);
                    traceauto = false;
                    std::cout << "tracing enabled; enter '*' after any exchange to see trace\n";
                }
                else if (command == "*TRACEAUTO") {
                    eliza.set_tracer(&trace);
                    traceauto = true;
                    std::cout << "tracing enabled\n";
                }
                else if (command == "*TRACEOFF") {
                    eliza.set_tracer(&notrace);
                    trace.clear();
                    traceauto = false;
                    std::cout << "tracing disabled\n";
                }
                else if (command == "*TRACEPRE") {
                    eliza.set_tracer(&pretrace);
                    trace.clear();
                    traceauto = false;
                    std::cout << "tracing PRE enabled\n";
                }
                else if (command == "*MAXTRAN") {
                    if (cmd_line.size() == 2) {
                        const int n = elizalogic::to_int(cmd_line[1]);
                        if (n < 0)
                            std::cout << "invalid number; e.g. '*maxtran 500' limits ELIZA to 500 transformations";
                        else
                            eliza.set_transformation_limit(n);
                    }
                    std::cout << eliza.transformation_limit();
                    if (eliza.transformation_limit() == 0)
                        std::cout << " (unlimited transformations)";
                    std::cout << "\n";
                }
                else if (command == "*CACM") {
                    std::cout <<
                        "Replaying conversation from Weizenbaum's January 1966 CACM paper.\n"
                        "Hit enter to see each exchange (use *traceauto to see the trace).\n";
                    cacm_index = 0;
                }
                else if (command == "*KEY") {
                    if (cmd_line.size() == 2) {
                        // print out the rule associated with the given keyword
                        std::string keyword = cmd_line[1];
                        if (keyword == "NONE")
                            keyword = elizalogic::special_rule_none;
                        const auto r = eliza_script.rules.find(keyword);
                        if (r != eliza_script.rules.end()) {
                            const auto & rule = r->second;
                            std::cout << rule->to_string();
                        }
                        else if (cmd_line[1] == "MEMORY")
                            std::cout << eliza_script.mem_rule->to_string();
                        else
                            std::cout << "No '" << cmd_line[1] << "' keyword found in current script\n";
                    }
                    else {
                        // print a list of all keywords
                        using pair = std::pair<std::string, int>;
                        std::vector<pair> v;
                        for (const auto & [key, rule] : eliza_script.rules) {
                            if (key == elizalogic::special_rule_none)
                                continue;
                            else
                                v.emplace_back(key, rule->precedence());
                        }
                        std::sort(v.begin(), v.end(),
                            [](const pair & a, const pair & b) {
                                return a.second > b.second or (a.second == b.second and a.first < b.first);
                            });
                        for (const auto & p : v)
                            std::cout << std::setw(3) << p.second << " " << p.first << "\n";
                        std::cout << "(" << v.size() << " keywords, plus MEMORY and NONE)\n";
                    }
                }
                else
                    std::cout << "Unknown command. Commands are\n" << command_help;
                continue;
            }

            const std::string response{eliza.response(userinput)};

            if (!quick) {
                // The doctor takes a moment to reflect before replying.
                // (Weizenbaum developed ELIZA on an IBM 7094 running CTSS.
                // It's quite likely it took a second or two before responding
                // to the user's statements.)
                sleep_ms(1500);
            }

            if (traceauto)
                std::cout << trace.text();

            print(response);

            if (cacm_index >= elizatest::weizenbaum_1966_cacm_conversation_size) {
                std::cout << "\n<end of CACM conversation>\n";
                cacm_index = -1;
            }
        }
    }
    catch (const std::exception & e) {
        std::cerr << "exception: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }
    catch (...) {
        std::cerr << "exception" << std::endl;
        return EXIT_FAILURE;
    }
}

// I've tried to make this respond to user input exactly as the original
// would have in 1966. I've also tried to communicate how ELIZA works and
// to make it usable.
