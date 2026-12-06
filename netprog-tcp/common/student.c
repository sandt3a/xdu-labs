#include "student.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void strip_eol(char *s)
{
    size_t len = strlen(s);

    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

static void copy_text(char *dst, size_t cap, const char *src)
{
    size_t len = strlen(src);

    if (len >= cap) {
        len = cap - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

int student_load_record(const char *path, int index, struct student *st)
{
    FILE *fp;
    char line[2048];
    int rc = -1;

    fp = fopen(path, "r");
    if (fp == NULL) {
        return -1;
    }

    /* name: */
    if (fgets(line, sizeof(line), fp) == NULL) {
        goto done;
    }
    if (fgets(st->name, sizeof(st->name), fp) == NULL) {
        goto done;
    }
    strip_eol(st->name);

    /* ID: */
    if (fgets(line, sizeof(line), fp) == NULL) {
        goto done;
    }
    if (fgets(line, sizeof(line), fp) == NULL) {
        goto done;
    }
    if (sscanf(line, "%lld", &st->ID) != 1) {
        goto done;
    }

    /* class: */
    if (fgets(line, sizeof(line), fp) == NULL) {
        goto done;
    }
    if (fgets(line, sizeof(line), fp) == NULL) {
        goto done;
    }
    if (sscanf(line, "%d", &st->class) != 1) {
        goto done;
    }

    /* grade: */
    if (fgets(line, sizeof(line), fp) == NULL) {
        goto done;
    }
    if (fgets(line, sizeof(line), fp) == NULL) {
        goto done;
    }
    if (sscanf(line, "%lf", &st->grade) != 1) {
        goto done;
    }

    /* image: */
    if (fgets(line, sizeof(line), fp) == NULL) {
        goto done;
    }
    if (fgets(st->image, sizeof(st->image), fp) == NULL) {
        goto done;
    }
    strip_eol(st->image);

    st->index = index;
    rc = 0;

done:
    fclose(fp);
    return rc;
}

void student_local_filename(char *buf, size_t cap, long long id, int index)
{
    snprintf(buf, cap, "student_%lld_%d.txt", id, index);
}

int student_write_local_file(const char *dir, const struct student *st,
                             char *path_out, size_t path_cap)
{
    char base[96];
    FILE *fp;
    int rc = 0;

    student_local_filename(base, sizeof(base), st->ID, st->index);
    if (dir != NULL && dir[0] != '\0') {
        snprintf(path_out, path_cap, "%s/%s", dir, base);
    } else {
        snprintf(path_out, path_cap, "%s", base);
    }

    fp = fopen(path_out, "w");
    if (fp == NULL) {
        return -1;
    }

    if (fprintf(fp, "student_id=%lld\n", st->ID) < 0) {
        rc = -1;
    }
    if (fprintf(fp, "student_index=%d\n", st->index) < 0) {
        rc = -1;
    }
    if (fprintf(fp, "name=%s\n", st->name) < 0) {
        rc = -1;
    }
    if (fprintf(fp, "class=%d\n", st->class) < 0) {
        rc = -1;
    }
    if (fprintf(fp, "grade=%.1f\n", st->grade) < 0) {
        rc = -1;
    }
    if (fprintf(fp, "image=%s\n", st->image) < 0) {
        rc = -1;
    }
    if (fclose(fp) != 0) {
        rc = -1;
    }
    return rc;
}

int student_read_local_file(const char *path, struct student *st)
{
    FILE *fp;
    char line[2048];
    int have_id = 0;
    int have_index = 0;
    int have_name = 0;
    int have_class = 0;
    int have_grade = 0;
    int have_image = 0;

    fp = fopen(path, "r");
    if (fp == NULL) {
        return -1;
    }

    while (fgets(line, sizeof(line), fp) != NULL) {
        strip_eol(line);
        if (strncmp(line, "student_id=", 11) == 0) {
            st->ID = strtoll(line + 11, NULL, 10);
            have_id = 1;
        } else if (strncmp(line, "student_index=", 14) == 0) {
            st->index = atoi(line + 14);
            have_index = 1;
        } else if (strncmp(line, "name=", 5) == 0) {
            copy_text(st->name, sizeof(st->name), line + 5);
            have_name = 1;
        } else if (strncmp(line, "class=", 6) == 0) {
            st->class = atoi(line + 6);
            have_class = 1;
        } else if (strncmp(line, "grade=", 6) == 0) {
            st->grade = strtod(line + 6, NULL);
            have_grade = 1;
        } else if (strncmp(line, "image=", 6) == 0) {
            copy_text(st->image, sizeof(st->image), line + 6);
            have_image = 1;
        }
    }
    fclose(fp);

    if (!have_id || !have_index || !have_name || !have_class || !have_grade ||
        !have_image) {
        return -1;
    }
    return 0;
}

void student_print_grade(double grade)
{
    unsigned int rounded = (unsigned int)(grade * 10.0 + 0.5);
    unsigned int whole = rounded / 10;
    unsigned int frac = rounded % 10;

    if (frac == 0) {
        printf("%u", whole);
    } else {
        printf("%u.%u", whole, frac);
    }
    printf("\n");
}

void student_print_item(const struct student *st, int byte)
{
    printf("%d\n", st->index);
    printf("%s\n", st->name);
    printf("%lld\n", st->ID);
    printf("%d\n", st->class);
    student_print_grade(st->grade);
    printf("%c%c\n", st->image[3 * byte], st->image[3 * byte + 1]);
}
