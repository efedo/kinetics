#pragma once
// Port of GET_DATE.HPP/.CPP: today's date for the reports, and the date
// prompts and helpers that went with it.
//
// v3.51 kept the last year it had seen in DATE.DAT and asked about a system
// year more than one away from it; here that year is the system's own, so
// the question does not come up.

#include "classic/screen.hpp"
#include "classic/task.hpp"

namespace classic {

class get_date {
    // (v3.51 also declared an int max_m_flag, never used.)
    Task<int> change_date(screen& scr, int& d, int& m, int& y);
    long get_factor(int d, int m, int y);  // days from a fixed origin
    // YES if d, m, y is a date from 1901 to 3999; an invalid month or day is
    // set to 0.
    int check_date(int& d, int& m, int& y);
    int YEAR;  // the year expected (v3.51: from DATE.DAT)
    Task<void> print_error(const char* s);

public:
    get_date();
    // Today's date. With display, shows it in a box at (xloc, yloc) and lets
    // the user change it: 0 for ESC, else 1. Without, draws nothing and
    // returns 1.
    Task<int> get_current_date(int xloc, int yloc, int& d, int& m, int& y, int ScrCol, int display);
    const char* get_month(int m);  // 1..12
    const char* get_day(int d);    // 0 = Sunday .. 6
    int get_any_day_of_week(int d, int m, int y);
    long days_between_dates(int d1, int m1, int y1, int d2, int m2, int y2);
    int get_max_m(int m, int y);  // days in the month (0 for no such month)
    // Edits a date as YYYY-MM-DD in scr (flag: show the current one) until
    // it is valid, ESC, DELETE (which clears it) or an Alt key; returns that
    // key.
    Task<int> get_new_date(int xloc, int yloc, const char* prompt, int& d, int& m, int& y, screen& scr, int flag,
                           int PromptCol, int StrCol);
    void date_to_sstring(char* s, int d, int m, int y);  // s: 11 characters
    void date_to_lstring(char* s, int d, int m, int y);  // s: 80 characters
    void sstring_to_date(const char* s, int& d, int& m, int& y);
    // Carries a month outside 1..12, then a day outside its month, into the
    // next or previous month and year.
    Task<void> check_day_month(int& d, int& m, int& y);
};

}  // namespace classic
