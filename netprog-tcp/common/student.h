#ifndef NETPROG_STUDENT_H
#define NETPROG_STUDENT_H

#include <stddef.h>

#define STUDENT_NAME_LEN 20
#define STUDENT_IMAGE_LEN 1000

struct student {
    int index;
    char name[STUDENT_NAME_LEN];
    long long ID;
    int class;
    double grade;
    char image[STUDENT_IMAGE_LEN];
};

/*
 * Load one record from a server-side data file (the format used by data/N).
 * The caller owns the single struct student instance.
 */
int student_load_record(const char *path, int index, struct student *st);

/*
 * Build the client-side file name: student_<ID>_<index>.txt.
 */
void student_local_filename(char *buf, size_t cap, long long id, int index);

/*
 * Write a received student in the client-side format and return the path.
 * This format is intentionally different from the server-side format.
 */
int student_write_local_file(const char *dir, const struct student *st,
                             char *path_out, size_t path_cap);

/*
 * Read a client-side file written by student_write_local_file().
 */
int student_read_local_file(const char *path, struct student *st);

/*
 * The following two helpers reproduce the scoring output of checkdata.c
 * byte for byte, including the grade rounding and image character rule.
 */
void student_print_grade(double grade);
void student_print_item(const struct student *st, int byte);

#endif
