#ifndef TEMPLATE_H
#define TEMPLATE_H

/*
 * template.h - A pragmatic subset of the Anki card-template language.
 *
 * Supports:
 *   {{Field}}            field substitution
 *   {{type:Field}}       hidden on the question, revealed on the answer
 *   {{hint:Field}}       treated as a plain field
 *   {{FrontSide}}        the rendered question (answer side only)
 *   {{#Field}}...{{/Field}}   conditional (render if field non-empty)
 *   {{^Field}}...{{/Field}}   inverted conditional (render if field empty)
 *
 * The rendered HTML is then reduced to plain UTF-8 text: tags are stripped,
 * <br>/<div>/<p> become line breaks, HTML entities are decoded, and any
 * [sound:file] reference is removed from the text and reported separately.
 */

typedef struct {
    char **names;   /* field names, length n */
    char **values;  /* field values, length n */
    int    n;
} FieldSet;

/*
 * Render `tmpl` against `fields`. If `is_answer` is non-zero, {{type:}} fields
 * are revealed and {{FrontSide}} expands to `frontside` (may be NULL).
 *
 * Returns a newly malloc'd plain-text string (caller frees). If `sound_out` is
 * non-NULL it receives a newly malloc'd copy of the first [sound:] filename
 * encountered, or NULL if none.
 */
char *template_render(const char *tmpl, const FieldSet *fields,
                      int is_answer, const char *frontside,
                      char **sound_out);

#endif /* TEMPLATE_H */
