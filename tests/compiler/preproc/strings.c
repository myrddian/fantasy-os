// Adjacent strings join after preprocessing; the joined spelling re-escapes the decoded bytes.
const char *a = "ab" "cd";
const char *b = "\x41" "\0" "\\" "\n" "\t\"";
const char *c = "\101\x42" "C"
    "D";
const char *d = "";
char e = '\n', f = '\x41', g = '\0', h = '\\';
