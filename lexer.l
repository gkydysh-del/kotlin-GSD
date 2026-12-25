%{                              /* بداية كود C اللي يتنسخ زي ما هو */
#include <stdio.h>              /* للطباعة */
#include <stdlib.h>             /* لإدارة الذاكرة و exit */
#include <string.h>             /* لدوال النصوص */
#include "parser.tab.h"         /* أرقام التوكنز اللي يولدها Bison */
// Define token names for printing
int line_count = 1;             /* رقم السطر الحالي */
int comment_start_line = 0;     /* السطر اللي بدا فيه التعليق الطويل */

char string_buffer[4096];       /* مخزن لتجميع النص بين علامتي التنصيص */
char *string_buffer_ptr;        /* مؤشر لمكان الكتابة داخل المخزن */

// Symbol table implementation (simple linked list)
typedef struct IdEntry {        /* عنصر في قائمة المعرفات */
    char *name;                 /* اسم المعرف */
    struct IdEntry *next;       /* العنصر التالي */
} IdEntry;                      /* نهاية تعريف العنصر */

IdEntry *identifier_list_head = NULL;           /* رأس القائمة، فاضية في البداية */

void add_to_symbol_table(const char *name);     /* تصريح: إضافة معرف */
void print_identifier_table(void);              /* تصريح: طباعة المعرفات */

// Updated to print line numbers
void print_token(int line, const char *token_type, const char *text) {   /* طباعة توكن */
    printf("L%-4d %-25s : %s\n", line, token_type, text);                /* رقم السطر ونوع التوكن ونصه */
}                                                                        /* نهاية الدالة */

void print_error(int line, const char *error_type, const char *text) {   /* طباعة خطأ */
    fprintf(stderr, "Error on line %d: %s %s\n", line, error_type, text);   /* على قناة الأخطاء */
}                                                                        /* نهاية الدالة */

int yywrap(void);               /* تصريح الدالة اللي ينادوها آخر الملف */

/* give every token its line number (used by bison @N.first_line) */
#define YY_USER_ACTION  yylloc.first_line = yylloc.last_line = line_count;   /* يتنفذ قبل كل قاعدة */
#define YY_DECL int raw_yylex(void)   /* yylex الحقيقية تحت */
int raw_yylex(void);                                      /* تصريح دالة flex بعد تغيير اسمها */
%}                              /* نهاية كود C */

/* لا نولدوا الدالتين input و unput لأننا ما نستعملوهمش */
%option noinput nounput

/* حالة خاصة: داخل تعليق طويل */
%x IN_COMMENT
/* حالة خاصة: داخل نص */
%x IN_STRING

/*Define regex for identifier */
/* المعرف: يبدا بحرف أو _ وبعده حروف أو أرقام أو _ */
ID      [a-zA-Z_][a-zA-Z0-9_]*

/* Integer constants (decimal, octal, hex) */
/* الأعداد الصحيحة: ست عشري أو ثماني أو عشري */
INT_CONST       0[xX][0-9a-fA-F]+|0[0-7]*|[1-9][0-9]*

/* Floating constants (simplified)*/
/* الأعداد العشرية: بنقطة أو بأس e */
FLOAT_CONST   ([0-9]+\.[0-9]+([eE][+-]?[0-9]+)?)|([0-9]+[eE][+-]?[0-9]+)

/* Character constants (simple)*/
/* حرف واحد بين علامتي ' أو رمز هروب */
CHAR_CONST   \'([^\'\\\n]|\\.)\'

/* بعد السطر الجاي تبدا قواعد التحليل: النمط ثم الإجراء */
%%
"/*"         { comment_start_line = line_count; BEGIN(IN_COMMENT); }   /* بداية تعليق طويل */
<IN_COMMENT>{                                             /* قواعد داخل التعليق */
"*/"       { BEGIN(INITIAL); }          /* نهاية التعليق، نرجعوا للحالة العادية */
\n         { line_count++; }            /* نعدوا الأسطر حتى داخل التعليق */
.          { /* Eat up comment characters */ }   /* نتجاهلوا أي حرف */
<<EOF>>    { print_error(comment_start_line, "Unterminated multi-line comment starting on line", ""); exit(1); }   /* تعليق ما تسكرش */
}                                                         /* نهاية البلوك */

\"           {                                 /* بداية نص */
    string_buffer_ptr = string_buffer;         /* المؤشر لبداية المخزن */
    *string_buffer_ptr++ = '"'; /* Add opening quote */
    *string_buffer_ptr = '\0';                 /* إنهاء النص مؤقتا */
    BEGIN(IN_STRING);                          /* ندخلوا حالة النص */
}                                              /* نهاية الإجراء */
<IN_STRING>{                                              /* قواعد داخل النص */
\"           { *string_buffer_ptr++ = '"'; /* Add closing quote */ *string_buffer_ptr = '\0'; print_token(line_count, "STRING_LITERAL", string_buffer); BEGIN(INITIAL);   /* نهاية النص */
               yylval.str = strdup(string_buffer);   /* نمرروا نسخة من النص للـ parser */
               return STRING_LITERAL; }              /* نرجعوا توكن النص */
([^\\\"\n]+) { strcpy(string_buffer_ptr, yytext); string_buffer_ptr += yyleng; }   /* حروف عادية */
(\\\")      { strcpy(string_buffer_ptr, yytext); string_buffer_ptr += yyleng; }    /* علامة تنصيص مهربة */
(\\[^\"])   { strcpy(string_buffer_ptr, yytext); string_buffer_ptr += yyleng; }    /* باقي رموز الهروب */
\n          { print_error(line_count, "Unterminated string literal", ""); line_count++; BEGIN(INITIAL); }   /* سطر جديد قبل إغلاق النص */
<<EOF>>     { print_error(line_count, "Unterminated string literal at end of file", ""); exit(1); }   /* الملف انتهى والنص مفتوح */
}                                                         /* نهاية البلوك */
\n                   { line_count++; } // Increment line counter
[ \t\r]+             ;   // skip other whitespace
"//".*               { /* skip single line comment, but it might contain a \n at the end, which the next rule will catch */ }   /* تعليق سطر واحد */
"#".*                { /* skip preprocessor directives */ }  
"import"             { return KEYWORD_IMPORT; }      /* استيراد */
"class"              { return KEYWORD_CLASS; }       /* كلاس */
"interface"          { return KEYWORD_INTERFACE; }   /* واجهة */
"object"             { return KEYWORD_OBJECT; }      /* أوبجكت */
"fun"                { return KEYWORD_FUN; }         /* دالة */
"val"                { return KEYWORD_VAL; }         /* متغير ثابت */
"var"                { return KEYWORD_VAR; }         /* متغير قابل للتغيير */
"if"                 { return KEYWORD_IF; }          /* لو */
"else"               { return KEYWORD_ELSE; }        /* وإلا */
"when"               { return KEYWORD_WHEN; }        /* اختيار متعدد */
"for"                { return KEYWORD_FOR; }         /* حلقة for */
"while"              { return KEYWORD_WHILE; }       /* حلقة while */
"return"             { return KEYWORD_RETURN; }      /* رجوع */
"break"              { return KEYWORD_BREAK; }       /* خروج من الحلقة */
"try"                { return KEYWORD_TRY; }         /* تجربة */
"catch"              { return KEYWORD_CATCH; }       /* التقاط الخطأ */
"this"               { return KEYWORD_THIS; }        /* الكائن الحالي */
"null"               { return NULL_CONST; }          /* القيمة الفارغة */
"true"|"false"       { return BOOL_CONST; }          /* قيمة منطقية */
"in"                 { return KEYWORD_IN; }          /* داخل */
"package"            { return KEYWORD_PACKAGE; }     /* الحزمة */
"do"                 { return KEYWORD_DO; }          /* بداية do-while */
"continue"           { return KEYWORD_CONTINUE; }    /* التكرار التالي */
"throw"              { return KEYWORD_THROW; }       /* رمي استثناء */
"finally"            { return KEYWORD_FINALLY; }     /* يتنفذ دائما */
"is"                 { return KEYWORD_IS; }          /* فحص النوع */
"!is"                { return KEYWORD_NOT_IS; }      /* ليس من النوع */
"as"                 { return KEYWORD_AS; }          /* تحويل النوع */
"as?"                { return OP_AS_SAFE; }          /* تحويل آمن */
"public"             { return MOD_PUBLIC; }          /* عام */
"private"            { return MOD_PRIVATE; }         /* خاص */
"protected"          { return MOD_PROTECTED; }       /* محمي */
"internal"           { return MOD_INTERNAL; }        /* داخل الموديول */
"abstract"           { return MOD_ABSTRACT; }        /* مجرد */
"final"              { return MOD_FINAL; }           /* نهائي لا يورث */
"open"               { return MOD_OPEN; }            /* قابل للوراثة */
"override"           { return MOD_OVERRIDE; }        /* إعادة تعريف */
"const"              { return MOD_CONST; }           /* ثابت وقت الترجمة */
"lateinit"           { return MOD_LATEINIT; }        /* تهيئة متأخرة */
"enum"               { return MOD_ENUM; }            /* تعداد */
"sealed"             { return MOD_SEALED; }          /* وراثة مقيدة */
"data"               { return MOD_DATA; }            /* كلاس بيانات */
"inner"              { return MOD_INNER; }           /* كلاس داخلي */
"inline"             { return MOD_INLINE; }          /* دالة مضمنة */
"suspend"            { return MOD_SUSPEND; }         /* دالة قابلة للتعليق */
"operator"           { return MOD_OPERATOR; }        /* دالة عملية */
"vararg"             { return MOD_VARARG; }          /* عدد معاملات متغير */
"annotation"         { return MOD_ANNOTATION; }      /* توصيف */
"infix"              { return MOD_INFIX; }           /* استدعاء بين طرفين */

{ID}                 {                               /* أي معرف */
                        add_to_symbol_table(yytext); /* نسجلوه في القائمة */
                        yylval.str = strdup(yytext); /* نمرروا اسمه للـ parser */
                        return IDENTIFIER;           /* نرجعوا توكن معرف */
                     }                               /* نهاية الإجراء */

{INT_CONST}          { yylval.str = strdup(yytext); return INT_CONST; }     /* عدد صحيح */
{FLOAT_CONST}        { yylval.str = strdup(yytext); return FLOAT_CONST; }   /* عدد عشري */
{CHAR_CONST}         { yylval.str = strdup(yytext); return CHAR_CONST; }    /* حرف */

"=="                 { return OP_EQ; }           /* يساوي */
"!="                 { return OP_NOT_EQ; }       /* لا يساوي */
"<="                 { return OP_LE; }           /* أصغر أو يساوي */
">="                 { return OP_GE; }           /* أكبر أو يساوي */
"&&"                 { return OP_AND; }          /* و */
"||"                 { return OP_OR; }           /* أو */
"->"                 { return OP_ARROW; }        /* سهم */
"?."                 { return OP_SAFE_NAV; }     /* وصول آمن */
"?:"                 { return OP_ELVIS; }        /* elvis: قيمة بديلة لو null */
".."                 { return OP_RANGE; }        /* مدى */
"+="                 { return OP_ADD_ASSIGN; }   /* جمع وإسناد */
"-="                 { return OP_SUB_ASSIGN; }   /* طرح وإسناد */
"*="                 { return OP_MUL_ASSIGN; }   /* ضرب وإسناد */
"/="                 { return OP_DIV_ASSIGN; }   /* قسمة وإسناد */
"%="                 { return OP_MOD_ASSIGN; }   /* باقي وإسناد */
"++"                 { return OP_INCR; }         /* زيادة 1 */
"--"                 { return OP_DECR; }         /* نقص 1 */

[+*/%=\-<>!(){}\[\];,.?:] { return yytext[0]; }  /* رمز من حرف واحد نرجعوه زي ما هو */
%%

void add_to_symbol_table(const char *name) {     // إضافة معرف للقائمة
    IdEntry *current = identifier_list_head;     // نبدوا من الرأس

    // Check if the symbol already exists to avoid duplicates
    while (current != NULL) {                    // نمروا على القائمة
        if (strcmp(current->name, name) == 0) {  // لو الاسم موجود
            return; // Already in the table
        }                                        // نهاية الشرط
        current = current->next;                 // العنصر التالي
    }                                            // نهاية الحلقة

    // If not found, create a new symbol and add it to the head of the list
    IdEntry *new_symbol = (IdEntry *)malloc(sizeof(IdEntry));   // حجز عنصر جديد
    if (!new_symbol) {                                          // لو الحجز فشل
        perror("Failed to allocate memory for symbol");         // رسالة خطأ
        exit(1);                                                // إيقاف
    }                                                           // نهاية الشرط
    new_symbol->name = strdup(name); // Use strdup to safely copy the identifier
    new_symbol->next = identifier_list_head;     // يأشر على الرأس القديم
    identifier_list_head = new_symbol;           // ويصبح هو الرأس
}                                                // نهاية الدالة

void print_identifier_table(void) {              // طباعة كل المعرفات
    printf("\n--- Unique Identifiers (lexer) ---\n");   // العنوان
    IdEntry *current = identifier_list_head;     // من الرأس
    while (current != NULL) {                    // نمروا على الكل
        printf("  %s\n", current->name);         // طباعة الاسم
        current = current->next;                 // التالي
    }                                            // نهاية الحلقة
    printf("-----------------------------------------\n");   // خط النهاية
}                                                // نهاية الدالة

int yywrap(void) {                               // تتنادى لما الملف يخلص
    return 1; // Signal that there are no more files to process
}                                                // نهاية الدالة

/* ===== إدراج ';' تلقائيا عند نهاية السطر ===== */
typedef struct { int t; YYSTYPE v; YYLTYPE loc; } Tok;    /* توكن محفوظ: رقمه وقيمته وموقعه */
static Tok q[4];                 /* توكنز مقروءة مقدما */
static int qn = 0;                                        /* عدد التوكنز في الطابور */

static Tok peek(int i) {                                  /* يقرأ التوكن رقم i بدون ما يستهلكه */
    while (qn <= i) {                                     /* اقرأ لين يوصل الطابور للمطلوب */
        q[qn].t = raw_yylex();                            /* رقم التوكن من flex */
        q[qn].v = yylval;                                 /* حفظ قيمته */
        q[qn].loc = yylloc;                               /* حفظ موقعه */
        qn++;                                             /* زاد الطابور */
    }                                                     /* نهاية البلوك */
    return q[i];                                          /* رجع التوكن */
}                                                         /* نهاية البلوك */

/* هل ممكن الجملة تنتهي بعد هذا التوكن؟ */
static int can_end(int t) {                               /* هل التوكن ممكن ينهي جملة؟ */
    switch (t) {                                          /* حسب نوع التوكن */
    case IDENTIFIER: case INT_CONST: case FLOAT_CONST: case CHAR_CONST:  /* الأسماء وبعض الثوابت */
    case STRING_LITERAL: case BOOL_CONST: case NULL_CONST: case KEYWORD_THIS:  /* باقي الثوابت و this */
    case KEYWORD_BREAK: case KEYWORD_CONTINUE: case KEYWORD_RETURN:  /* كلمات القفز */
    case OP_INCR: case OP_DECR: case ')': case ']': case '}': case '?': case '>':  /* الزيادة والأقواس المغلقة ونهاية النوع */
        return 1;                                         /* نعم */
    }                                                     /* نهاية البلوك */
    return 0;                                             /* لا */
}                                                         /* نهاية البلوك */

/* هل هذا التوكن تكملة للسطر اللي قبله؟ */
static int continues(int t) {                             /* هل التوكن يكمل السطر السابق؟ */
    switch (t) {                                          /* حسب نوع التوكن */
    case '.': case OP_SAFE_NAV: case OP_ELVIS: case OP_AND: case OP_OR:  /* عمليات تربط بالسطر السابق */
    case KEYWORD_AS: case OP_AS_SAFE: case KEYWORD_CATCH: case KEYWORD_FINALLY:  /* تحويل النوع و catch و finally */
    case '{': case '=': case ':': case ')': case ']': case ';':  /* أقواس ورموز تكمل الجملة */
        return 1;                                         /* نعم */
    case KEYWORD_ELSE:                                    /* else لها معاملة خاصة */
        return peek(1).t != OP_ARROW;   /* else -> داخل when جملة جديدة */
    }                                                     /* نهاية البلوك */
    return 0;                                             /* لا */
}                                                         /* نهاية البلوك */

int yylex(void) {                                         /* الدالة اللي يناديها Bison */
    static int last = 0, last_line = 0;                   /* آخر توكن وسطره */
    static int depth = 0, cond_next = 0, cond_closed = 0;  /* عمق الأقواس وحالة الشرط */
    static char open_ch[512], is_cond[512];               /* نوع كل قوس وهل هو قوس شرط */
    static int do_depth[128], dos = 0;                    /* أماكن do المفتوحة */

    Tok n = peek(0);                                      /* التوكن القادم */

    int in_parens = depth > 0 && depth < 512 && (open_ch[depth] == '(' || open_ch[depth] == '[');  /* هل نحن داخل () أو [] */
    int boundary = n.t == 0 || n.t == '}' || n.loc.first_line > last_line;  /* سطر جديد أو } أو نهاية الملف */
    if (!in_parens && boundary && !cond_closed && can_end(last) && (n.t == 0 || !continues(n.t))) {  /* هل نضيف ; هنا؟ */
        last = ';';                                       /* سجل أن آخر توكن ; */
        yylloc.first_line = yylloc.last_line = last_line;  /* سطر ; هو سطر الجملة */
        return ';';                                       /* رجع ; المضافة */
    }                                                     /* نهاية البلوك */

    /* استهلاك التوكن */
    for (int i = 1; i < qn; i++) q[i - 1] = q[i];         /* حرك الطابور خطوة */
    qn--;                                                 /* نقص العدد */
    cond_closed = 0;                                      /* صفر علامة إغلاق الشرط */

    if (n.t == KEYWORD_DO && dos < 128) do_depth[dos++] = depth;  /* احفظ عمق do */
    if (n.t == KEYWORD_IF || n.t == KEYWORD_FOR || n.t == KEYWORD_WHEN) cond_next = 1;  /* الجاي قوس شرط */
    if (n.t == KEYWORD_WHILE) {                           /* معالجة while */
        if (dos > 0 && do_depth[dos - 1] == depth) dos--;   /* while تبع do */
        else cond_next = 1;                               /* while عادية: الجاي قوس شرط */
    }                                                     /* نهاية البلوك */
    if (n.t == '(' || n.t == '[' || n.t == '{') {         /* فتح قوس */
        if (++depth < 512) {                              /* زيادة العمق */
            open_ch[depth] = (char)n.t;                   /* حفظ نوع القوس */
            is_cond[depth] = (n.t == '(' && cond_next);   /* هل هو قوس شرط */
        }                                                 /* نهاية البلوك */
        cond_next = 0;                                    /* انتهى انتظار القوس */
    }                                                     /* نهاية البلوك */
    if ((n.t == ')' || n.t == ']' || n.t == '}') && depth > 0) {  /* إغلاق قوس */
        if (depth < 512) cond_closed = is_cond[depth];   /* الجسم ممكن يكون بالسطر الجاي */
        depth--;                                          /* نقص العمق */
    }                                                     /* نهاية البلوك */

    last = n.t;                                           /* حفظ آخر توكن */
    last_line = n.loc.last_line;                          /* حفظ سطره */
    yylval = n.v;                                         /* مرر القيمة لـ Bison */
    yylloc = n.loc;                                       /* مرر الموقع لـ Bison */
    return n.t;                                           /* رجع التوكن */
}                                                         /* نهاية البلوك */
