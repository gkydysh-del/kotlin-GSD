#include <stdio.h>    /* مكتبة الإدخال والإخراج */
#include <stdlib.h>   /* مكتبة إدارة الذاكرة والخروج من البرنامج */
#include <string.h>   /* مكتبة التعامل مع النصوص */
#include "symbol_table.h"   /* ملف تعريفات جدول الرموز */

extern int line_count;            /* رقم السطر الحالي، معرف في المحلل اللغوي */

int semantic_errors   = 0;        /* عداد الأخطاء الدلالية */
int semantic_warnings = 0;        /* عداد التحذيرات الدلالية */

static Scope *global_scope  = NULL;   /* النطاق العام (نطاق الملف) */
static Scope *builtin_scope = NULL;   /* نطاق الأسماء المدمجة في اللغة */
static Scope *cur_scope     = NULL;   /* النطاق اللي احني فيه توا */

/* ----------------------------------------------------------------------
 *  دوال مساعدة صغيرة
 * -------------------------------------------------------------------- */
static int current_decl_line = 0;     /* رقم سطر التعريف الحالي */

void set_decl_line(int line) {        /* دالة تحدد سطر التعريف */
    current_decl_line = line;         /* نخزن رقم السطر */
}                                     /* نهاية الدالة */

static void *xmalloc(size_t n) {      /* حجز ذاكرة مع فحص النجاح */
    void *p = calloc(1, n);           /* نحجز n بايت ونصفرها */
    if (!p) { fprintf(stderr, "Fatal: out of memory\n"); exit(1); }   /* لو فشل الحجز نوقف البرنامج */
    return p;                         /* نرجع مؤشر الذاكرة */
}                                     /* نهاية الدالة */

static char *xstrdup(const char *s) { /* نسخ نص مع فحص النجاح */
    char *p = strdup(s ? s : "");     /* ننسخ النص، ولو NULL ننسخ نص فاضي */
    if (!p) { fprintf(stderr, "Fatal: out of memory\n"); exit(1); }   /* لو فشل النسخ نوقف البرنامج */
    return p;                         /* نرجع النسخة */
}                                     /* نهاية الدالة */

static void append_str(char *buf, int size, const char *s) {   /* إضافة نص لآخر المخزن بأمان */
    int len = (int)strlen(buf);       /* طول النص الموجود */
    if (len + 1 < size) strncat(buf, s, size - len - 1);   /* نضيف على قد المساحة الباقية */
}                                     /* نهاية الدالة */

/* ----------------------------------------------------------------------
 *  الأنواع (Types)
 * -------------------------------------------------------------------- */
Type *create_base_type(const char *name, TypeList *type_args) {   /* إنشاء نوع أساسي */
    Type *t = xmalloc(sizeof(Type));  /* نحجز ذاكرة للنوع */
    t->kind = TYPE_BASE;              /* صنفه: نوع أساسي */
    t->name = xstrdup(name);          /* اسم النوع */
    t->type_args = type_args;         /* المعاملات العامة مثل List<Int> */
    return t;                         /* نرجع النوع */
}                                     /* نهاية الدالة */

Type *create_nullable_type(Type *inner) {   /* إنشاء نوع يقبل null */
    Type *t = xmalloc(sizeof(Type));  /* نحجز ذاكرة */
    t->kind = TYPE_NULLABLE;          /* صنفه: يقبل null */
    t->inner = inner;                 /* النوع الداخلي */
    return t;                         /* نرجع النوع */
}                                     /* نهاية الدالة */

Type *create_function_type(TypeList *params, Type *ret) {   /* إنشاء نوع دالة */
    Type *t = xmalloc(sizeof(Type));  /* نحجز ذاكرة */
    t->kind = TYPE_FUNCTION;          /* صنفه: دالة */
    t->fn_params = params;            /* أنواع المعاملات */
    t->fn_return = ret;               /* نوع الإرجاع */
    return t;                         /* نرجع النوع */
}                                     /* نهاية الدالة */

/* a.b.C  -> نوع أساسي واحد اسمه "a.b.C" */
Type *qualify_type(Type *outer, const char *name, TypeList *args) {   /* تكوين اسم مؤهل */
    char buf[256];                    /* مخزن مؤقت للاسم */
    snprintf(buf, sizeof buf, "%s.%s", outer->name ? outer->name : "?", name);   /* ندمج الاسمين بنقطة */
    return create_base_type(buf, args);   /* نرجع نوع بالاسم الجديد */
}                                     /* نهاية الدالة */

TypeList *typelist_append(TypeList *list, Type *t) {   /* إضافة نوع لقائمة الأنواع */
    TypeList *n = xmalloc(sizeof(TypeList));   /* عقدة جديدة */
    n->type = t;                      /* نحط النوع فيها */
    if (!list) return n;              /* لو القائمة فاضية، العقدة هي القائمة */
    TypeList *p = list;               /* نبدا من أول القائمة */
    while (p->next) p = p->next;      /* نمشي لآخر عقدة */
    p->next = n;                      /* نربط العقدة الجديدة */
    return list;                      /* نرجع رأس القائمة */
}                                     /* نهاية الدالة */

void type_to_string(Type *t, char *buf, int size) {   /* تحويل النوع إلى نص */
    if (!t) { append_str(buf, size, "<inferred>"); return; }   /* لو ما فيش نوع، معناه يستنتج */
    switch (t->kind) {                /* حسب صنف النوع */
    case TYPE_BASE:                   /* نوع أساسي */
        append_str(buf, size, t->name);   /* نكتب اسمه */
        if (t->type_args) {           /* لو عنده معاملات عامة */
            append_str(buf, size, "<");   /* نفتح القوس */
            for (TypeList *l = t->type_args; l; l = l->next) {   /* نلف على المعاملات */
                type_to_string(l->type, buf, size);   /* نكتب كل نوع (استدعاء ذاتي) */
                if (l->next) append_str(buf, size, ", ");   /* فاصلة بين الأنواع */
            }                         /* نهاية الحلقة */
            append_str(buf, size, ">");   /* نسكر القوس */
        }                             /* نهاية الشرط */
        break;                        /* خروج من الحالة */
    case TYPE_NULLABLE:               /* نوع يقبل null */
        type_to_string(t->inner, buf, size);   /* نكتب النوع الداخلي */
        append_str(buf, size, "?");   /* نضيف علامة الاستفهام */
        break;                        /* خروج من الحالة */
    case TYPE_FUNCTION:               /* نوع دالة */
        append_str(buf, size, "(");   /* قوس المعاملات */
        for (TypeList *l = t->fn_params; l; l = l->next) {   /* نلف على المعاملات */
            type_to_string(l->type, buf, size);   /* نكتب نوع المعامل */
            if (l->next) append_str(buf, size, ", ");   /* فاصلة */
        }                             /* نهاية الحلقة */
        append_str(buf, size, ") -> ");   /* سهم الإرجاع */
        type_to_string(t->fn_return, buf, size);   /* نكتب نوع الإرجاع */
        break;                        /* خروج من الحالة */
    }                                 /* نهاية switch */
}                                     /* نهاية الدالة */

void print_type(Type *t) {            /* طباعة النوع */
    char buf[256] = "";               /* مخزن فاضي */
    type_to_string(t, buf, sizeof buf);   /* نحول النوع لنص */
    printf("%s", buf);                /* نطبعه */
}                                     /* نهاية الدالة */

/* ----------------------------------------------------------------------
 *  الرموز (Symbols)
 * -------------------------------------------------------------------- */
Symbol *create_symbol(const char *name, Type *type, SymbolKind kind, int flags) {   /* إنشاء رمز */
    Symbol *s = xmalloc(sizeof(Symbol));   /* نحجز ذاكرة للرمز */
    s->name  = xstrdup(name);         /* اسم الرمز */
    s->type  = type;                  /* نوعه */
    s->kind  = kind;                  /* صنفه: متغير، دالة، صنف... */
    s->flags = flags;                 /* المحددات مثل public و private */
    s->line  = line_count;            /* رقم سطر التعريف */
    return s;                         /* نرجع الرمز */
}                                     /* نهاية الدالة */

Symbol *append_symbol(Symbol *list, Symbol *s) {   /* إضافة رمز لآخر قائمة */
    if (!list) return s;              /* لو القائمة فاضية */
    Symbol *p = list;                 /* نبدا من الأول */
    while (p->next) p = p->next;      /* نمشي للآخر */
    p->next = s;                      /* نربط الرمز */
    return list;                      /* نرجع رأس القائمة */
}                                     /* نهاية الدالة */

/* "(Int,String)" - تستعمل لمقارنة تواقيع الدوال */
static void signature_of(Symbol *params, char *buf, int size) {   /* تكوين توقيع الدالة */
    buf[0] = '\0';                    /* نفرغ المخزن */
    append_str(buf, size, "(");       /* قوس البداية */
    for (Symbol *p = params; p; p = p->next) {   /* نلف على المعاملات */
        type_to_string(p->type, buf, size);   /* نضيف نوع المعامل */
        if (p->next) append_str(buf, size, ",");   /* فاصلة */
    }                                 /* نهاية الحلقة */
    append_str(buf, size, ")");       /* قوس النهاية */
}                                     /* نهاية الدالة */

static const char *kind_name(SymbolKind k) {   /* اسم صنف الرمز للطباعة */
    switch (k) {                      /* حسب الصنف */
    case SYM_VAL:       return "val";        /* قيمة ثابتة */
    case SYM_VAR:       return "var";        /* متغير */
    case SYM_PARAM:     return "param";      /* معامل */
    case SYM_FUNCTION:  return "fun";        /* دالة */
    case SYM_CLASS:     return "class";      /* صنف */
    case SYM_INTERFACE: return "interface";  /* واجهة */
    case SYM_OBJECT:    return "object";     /* كائن */
    }                                 /* نهاية switch */
    return "?";                       /* صنف غير معروف */
}                                     /* نهاية الدالة */

static const char *scope_kind_name(ScopeKind k) {   /* اسم صنف النطاق للطباعة */
    switch (k) {                      /* حسب الصنف */
    case SCOPE_BUILTIN:  return "builtin";             /* الأسماء المدمجة */
    case SCOPE_GLOBAL:   return "global";              /* النطاق العام */
    case SCOPE_CTOR:     return "constructor-params";  /* معاملات الباني */
    case SCOPE_CLASS:    return "class-body";          /* جسم الصنف */
    case SCOPE_FUNCTION: return "function-params";     /* معاملات الدالة */
    case SCOPE_BLOCK:    return "block";               /* كتلة أوامر */
    }                                 /* نهاية switch */
    return "?";                       /* غير معروف */
}                                     /* نهاية الدالة */

/* الإدراج المشترك: فحص إعادة التعريف وتعارض التحميل الزائد */
static Symbol *insert_node(Symbol *s) {   /* إدراج رمز في النطاق الحالي */
    if (!cur_scope) return NULL;      /* لو ما فيش نطاق ما نقدروش ندرج */

    for (Symbol *e = cur_scope->head; e; e = e->next) {   /* نلف على رموز النطاق */
        if (strcmp(e->name, s->name) != 0) continue;   /* اسم مختلف، نعديه */

        int e_fun = (e->kind == SYM_FUNCTION);   /* هل القديم دالة؟ */
        int s_fun = (s->kind == SYM_FUNCTION);   /* هل الجديد دالة؟ */
        if (e_fun != s_fun) continue;       /* val x و fun x مسموح يكونوا مع بعض */

        if (s_fun) {                  /* لو الاثنين دوال */
            char a[256], b[256];      /* مخزنين للتواقيع */
            signature_of(e->params, a, sizeof a);   /* توقيع القديمة */
            signature_of(s->params, b, sizeof b);   /* توقيع الجديدة */
            if (strcmp(a, b) == 0) {  /* لو التوقيعين متطابقين */
                fprintf(stderr,       /* نطبع خطأ تعارض */
                    "Semantic Error (line %d): conflicting overloads: "
                    "function '%s%s' is already declared in this scope "
                    "(line %d).\n", line_count, s->name, b, e->line);
                semantic_errors++;    /* نزيد عداد الأخطاء */
                return NULL;          /* ما ندرجوش */
            }                         /* نهاية شرط التطابق */
        } else {                      /* لو مش دوال */
            fprintf(stderr,           /* نطبع خطأ إعادة تعريف */
                "Semantic Error (line %d): redeclaration of '%s' "
                "(first declared on line %d).\n",
                line_count, s->name, e->line);
            semantic_errors++;        /* نزيد عداد الأخطاء */
            return NULL;              /* ما ندرجوش */
        }                             /* نهاية else */
    }                                 /* نهاية الحلقة */

    s->scope = cur_scope;             /* نربط الرمز بنطاقه */
    s->next  = NULL;                  /* هو آخر رمز */
    if (cur_scope->tail) cur_scope->tail->next = s;   /* لو فيه رموز، نحطه بعد الأخير */
    else                 cur_scope->head = s;         /* وإلا يكون الأول */
    cur_scope->tail = s;              /* نحدث الذيل */
    return s;                         /* نرجع الرمز */
}                                     /* نهاية الدالة */

Symbol *insert_symbol(const char *name, Type *type, SymbolKind kind, int flags) {   /* إنشاء وإدراج رمز */
    return insert_node(create_symbol(name, type, kind, flags));   /* ننشئه وندرجه */
}                                     /* نهاية الدالة */

Symbol *declare_function(const char *name, Symbol *params, Type *ret, int flags) {   /* تعريف دالة */
    Symbol *f = create_symbol(name, ret, SYM_FUNCTION, flags);   /* رمز من صنف دالة */
    f->params = params;                 /* حقل type هو نوع الإرجاع، وهنا المعاملات */
    return insert_node(f);            /* ندرجها */
}                                     /* نهاية الدالة */

Symbol *lookup_symbol_current_scope(const char *name) {   /* البحث في النطاق الحالي بس */
    if (!cur_scope) return NULL;      /* ما فيش نطاق */
    for (Symbol *s = cur_scope->head; s; s = s->next)   /* نلف على الرموز */
        if (strcmp(s->name, name) == 0) return s;       /* لقيناه */
    return NULL;                      /* مش موجود */
}                                     /* نهاية الدالة */

/* البحث من النطاق الحالي صعوداً للنطاقات الأب */
Symbol *lookup_symbol(const char *name) {   /* البحث عن رمز */
    for (Scope *sc = cur_scope; sc; sc = sc->parent)    /* من الداخل للخارج */
        for (Symbol *s = sc->head; s; s = s->next)      /* رموز كل نطاق */
            if (strcmp(s->name, name) == 0) return s;   /* أول تطابق */
    return NULL;                      /* مش موجود */
}                                     /* نهاية الدالة */

/* ----------------------------------------------------------------------
 *  النطاقات (Scopes)
 * -------------------------------------------------------------------- */
Scope *current_scope(void) { return cur_scope; }   /* ترجع النطاق الحالي */

Scope *enter_scope(ScopeKind kind, const char *name) {   /* الدخول في نطاق جديد */
    Scope *sc = xmalloc(sizeof(Scope));   /* نحجز ذاكرة للنطاق */
    sc->kind   = kind;                /* صنفه */
    sc->name   = xstrdup(name);       /* اسمه */
    sc->parent = cur_scope;           /* الأب هو النطاق الحالي */
    sc->level  = cur_scope ? cur_scope->level + 1 : 0;   /* مستوى العمق */
    if (cur_scope) {                    /* نحتفظ بكل النطاقات للطباعة في الآخر */
        if (cur_scope->last_child) cur_scope->last_child->next_sibling = sc;   /* نضيفه بعد آخر أخ */
        else                       cur_scope->first_child = sc;               /* أو يكون أول ابن */
        cur_scope->last_child = sc;   /* نحدث آخر ابن */
    }                                 /* نهاية الشرط */
    cur_scope = sc;                   /* ولى هو النطاق الحالي */
    return sc;                        /* نرجعه */
}                                     /* نهاية الدالة */

void leave_scope(void) {              /* الخروج من النطاق */
    /* ما نطلعوش أبداً من النطاق العام (نطاق المدمجات فوقه) */
    if (cur_scope && cur_scope != global_scope && cur_scope->parent)   /* لو الخروج مسموح */
        cur_scope = cur_scope->parent;   /* نرجعو للأب */
}                                     /* نهاية الدالة */

void add_parameters_to_scope(Symbol *params) {   /* إضافة المعاملات للنطاق */
    for (Symbol *p = params; p; p = p->next)     /* نلف على المعاملات */
        insert_symbol(p->name, p->type, p->kind, p->flags);   /* ندرج كل معامل */
}                                     /* نهاية الدالة */

void enter_class_scopes(const char *name, Symbol *ctor_params) {   /* فتح نطاقات الصنف */
    enter_scope(SCOPE_CTOR, name);    /* نطاق معاملات الباني */
    for (Symbol *p = ctor_params; p; p = p->next)   /* نلف على المعاملات */
        if (p->kind == SYM_PARAM)     /* المعاملات العادية بس */
            insert_symbol(p->name, p->type, p->kind, p->flags);   /* ندرجها */

    enter_scope(SCOPE_CLASS, name);   /* نطاق جسم الصنف */
    for (Symbol *p = ctor_params; p; p = p->next)   /* نلف مرة ثانية */
        if (p->kind != SYM_PARAM)       /* معامل val أو var يعتبر خاصية */
            insert_symbol(p->name, p->type, p->kind, p->flags);   /* ندرجها */
}                                     /* نهاية الدالة */

void leave_class_scopes(void) {       /* الخروج من نطاقات الصنف */
    leave_scope();                    /* نطلع من جسم الصنف */
    leave_scope();                    /* نطلع من نطاق الباني */
}                                     /* نهاية الدالة */

/* ----------------------------------------------------------------------
 *  الأسماء المدمجة
 * -------------------------------------------------------------------- */
static void add_builtins(void) {      /* إضافة أسماء Kotlin الجاهزة */
    static const char *classes[] = {  /* قائمة الأصناف المدمجة */
        "Any", "Nothing", "Unit", "Boolean", "Byte", "Short", "Int", "Long",
        "Float", "Double", "Char", "String", "Array", "IntArray", "List",
        "MutableList", "Set", "MutableSet", "Map", "MutableMap", "Pair",
        "Exception", "RuntimeException", "IllegalArgumentException",
        "IllegalStateException", "Throwable", "Comparable", "Iterator", NULL   /* NULL علامة النهاية */
    };                                /* نهاية القائمة */
    static const char *funcs[] = {    /* قائمة الدوال المدمجة */
        "println", "print", "readLine", "listOf", "mutableListOf", "arrayOf",
        "intArrayOf", "setOf", "mutableSetOf", "mapOf", "mutableMapOf",
        "emptyList", "require", "check", "error", "TODO", "run", "with",
        "let", "apply", "also", "maxOf", "minOf", "to", "repeat", NULL   /* NULL علامة النهاية */
    };                                /* نهاية القائمة */
    for (int i = 0; classes[i]; i++)  /* نلف على الأصناف */
        insert_symbol(classes[i], create_base_type(classes[i], NULL), SYM_CLASS, MODF_PUBLIC);   /* ندرج الصنف */
    for (int i = 0; funcs[i]; i++)    /* نلف على الدوال */
        declare_function(funcs[i], NULL, NULL, MODF_PUBLIC);   /* ندرج الدالة */
}                                     /* نهاية الدالة */

void init_symbol_table(void) {        /* تهيئة جدول الرموز */
    cur_scope = NULL;                 /* نبدو من الصفر */
    builtin_scope = enter_scope(SCOPE_BUILTIN, "builtin");   /* نطاق المدمجات */
    add_builtins();                   /* نعبيه */
    global_scope = enter_scope(SCOPE_GLOBAL, "file");        /* نطاق الملف */
}                                     /* نهاية الدالة */

/* ----------------------------------------------------------------------
 *  الفحص المؤجل للمراجع
 *
 *  المواصفة، الفصل 6: في نطاقات التصريح (المستوى العام وجسم الصنف)
 *  مسموح نستعملو الاسم قبل تعريفه، أما في الكتل فلا.
 *  المرور الواحد ما يعرفش الحالة الأولى، فالاسم اللي ما نلقوهش
 *  وقت استعماله نسجلوه ونفحصوه مرة ثانية في الآخر.
 * -------------------------------------------------------------------- */
typedef struct Pending {              /* مرجع معلق */
    char *name;                       /* الاسم المستعمل */
    Scope *scope;                     /* النطاق اللي استعمل فيه */
    int line;                         /* رقم السطر */
    struct Pending *next;             /* المرجع التالي */
} Pending;                            /* نهاية الهيكل */

static Pending *pending_head = NULL, *pending_tail = NULL;   /* أول وآخر القائمة */

void record_reference(const char *name) {   /* تسجيل مرجع للفحص بعدين */
    Pending *p = xmalloc(sizeof(Pending));  /* عقدة جديدة */
    p->name  = xstrdup(name);         /* نخزن الاسم */
    p->scope = cur_scope;             /* والنطاق */
    p->line  = line_count;            /* والسطر */
    if (pending_tail) pending_tail->next = p; else pending_head = p;   /* نربطها في القائمة */
    pending_tail = p;                 /* نحدث الذيل */
}                                     /* نهاية الدالة */

void resolve_pending_references(void) {   /* فحص المراجع المعلقة */
    for (Pending *p = pending_head; p; p = p->next) {   /* نلف عليها */
        Symbol *found = NULL;         /* مازال ما لقيناه */
        for (Scope *sc = p->scope; sc && !found; sc = sc->parent)   /* من نطاقه للأعلى */
            for (Symbol *s = sc->head; s; s = s->next)              /* رموز النطاق */
                if (strcmp(s->name, p->name) == 0) { found = s; break; }   /* لقيناه */

        if (!found) {                 /* الاسم مش موجود */
            fprintf(stderr,           /* نطبع تحذير */
                "Semantic Warning (line %d): unresolved reference '%s'.\n",
                p->line, p->name);
            semantic_warnings++;      /* نزيد عداد التحذيرات */
        } else if (found->scope->kind == SCOPE_BLOCK) {   /* متعرف في كتلة بعد استعماله */
            fprintf(stderr,           /* نطبع خطأ */
                "Semantic Error (line %d): '%s' is used before its "
                "declaration (declared on line %d).\n",
                p->line, p->name, found->line);
            semantic_errors++;        /* نزيد عداد الأخطاء */
        }                             /* نهاية الشرط */
        /* لو لقيناه في النطاق العام أو نطاق الصنف: المرجع المسبق مسموح */
    }                                 /* نهاية الحلقة */
}                                     /* نهاية الدالة */

/* ----------------------------------------------------------------------
 *  الطباعة
 * -------------------------------------------------------------------- */
static void modifiers_to_string(int f, char *buf, int size) {   /* تحويل المحددات لنص */
    static const struct { int bit; const char *name; } tbl[] = {   /* جدول: البت واسمه */
        {MODF_PUBLIC,"public"},{MODF_PRIVATE,"private"},{MODF_PROTECTED,"protected"},
        {MODF_INTERNAL,"internal"},{MODF_ABSTRACT,"abstract"},{MODF_FINAL,"final"},
        {MODF_OPEN,"open"},{MODF_OVERRIDE,"override"},{MODF_CONST,"const"},
        {MODF_LATEINIT,"lateinit"},{MODF_ENUM,"enum"},{MODF_SEALED,"sealed"},
        {MODF_DATA,"data"},{MODF_INNER,"inner"},{MODF_INLINE,"inline"},
        {MODF_SUSPEND,"suspend"},{MODF_OPERATOR,"operator"},{MODF_VARARG,"vararg"},
        {MODF_ANNOTATION,"annotation"},{MODF_INFIX,"infix"}
    };                                /* نهاية الجدول */
    buf[0] = '\0';                    /* نفرغ المخزن */
    for (unsigned i = 0; i < sizeof tbl / sizeof tbl[0]; i++)   /* نلف على الجدول */
        if (f & tbl[i].bit) {         /* لو البت مفعل */
            if (buf[0]) append_str(buf, size, " ");   /* مسافة بين الأسماء */
            append_str(buf, size, tbl[i].name);       /* نضيف الاسم */
        }                             /* نهاية الشرط */
    if (!buf[0]) append_str(buf, size, "-");   /* لو ما فيش محددات نكتب شرطة */
}                                     /* نهاية الدالة */

static void symbol_type_string(Symbol *s, char *buf, int size) {   /* نص نوع الرمز */
    buf[0] = '\0';                    /* نفرغ المخزن */
    if (s->kind == SYM_FUNCTION) {    /* لو دالة */
        append_str(buf, size, "(");   /* قوس المعاملات */
        for (Symbol *p = s->params; p; p = p->next) {   /* نلف على المعاملات */
            append_str(buf, size, p->name);    /* اسم المعامل */
            append_str(buf, size, ": ");       /* نقطتين */
            type_to_string(p->type, buf, size);   /* نوعه */
            if (p->next) append_str(buf, size, ", ");   /* فاصلة */
        }                             /* نهاية الحلقة */
        append_str(buf, size, ") -> ");   /* سهم الإرجاع */
        type_to_string(s->type, buf, size);   /* نوع الإرجاع */
    } else if (s->kind == SYM_CLASS || s->kind == SYM_INTERFACE || s->kind == SYM_OBJECT) {   /* صنف أو واجهة أو كائن */
        append_str(buf, size, "-");   /* ما عندهاش نوع نعرضه */
    } else {                          /* متغير أو معامل */
        type_to_string(s->type, buf, size);   /* نكتب نوعه */
    }                                 /* نهاية الشرط */
}                                     /* نهاية الدالة */

static void print_scope(Scope *sc, int indent) {   /* طباعة نطاق وأبنائه */
    char pad[64];                     /* مخزن المسافات */
    int n = indent * 4; if (n > 60) n = 60;   /* 4 مسافات لكل مستوى، وأقصاها 60 */
    memset(pad, ' ', n); pad[n] = '\0';       /* نعبي المسافات ونسكر النص */

    if (sc->kind == SCOPE_BUILTIN) {  /* نطاق المدمجات */
        int cnt = 0;                  /* عداد */
        for (Symbol *s = sc->head; s; s = s->next) cnt++;   /* نعد الأسماء */
        printf("%sScope: builtin (%d predefined names, hidden)\n", pad, cnt);   /* نطبع العدد بس */
    } else {                          /* باقي النطاقات */
        printf("%sScope: %s '%s' (level %d)\n", pad, scope_kind_name(sc->kind), sc->name, sc->level);   /* عنوان النطاق */
        if (!sc->head) printf("%s  (no symbols)\n", pad);   /* لو ما فيهش رموز */
        for (Symbol *s = sc->head; s; s = s->next) {   /* نلف على الرموز */
            char t[512], m[128];      /* مخزن للنوع ومخزن للمحددات */
            symbol_type_string(s, t, sizeof t);        /* نص النوع */
            modifiers_to_string(s->flags, m, sizeof m);   /* نص المحددات */
            printf("%s  %-10s %-12s type: %-34s mods: %-18s line %d\n",   /* طباعة منسقة */
                   pad, kind_name(s->kind), s->name, t, m, s->line);
        }                             /* نهاية الحلقة */
    }                                 /* نهاية else */
    for (Scope *c = sc->first_child; c; c = c->next_sibling)   /* نلف على النطاقات الأبناء */
        print_scope(c, indent + 1);   /* نطبعهم بمسافة أكبر */
}                                     /* نهاية الدالة */

void print_symbol_table(void) {       /* طباعة جدول الرموز كامل */
    printf("\n================ Kotlin Symbol Table ================\n");   /* رأس الجدول */
    if (builtin_scope) print_scope(builtin_scope, 0);   /* نبدو من الجذر */
    printf("=====================================================\n");    /* نهاية الجدول */
}                                     /* نهاية الدالة */