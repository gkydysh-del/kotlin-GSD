#include <stdio.h>       // الطباعة
#include <stdlib.h>      // الذاكرة و exit
#include <string.h>      // دوال النصوص
#include <stdarg.h>      // دوال بعدد معاملات متغير
#include <ctype.h>       // فحص الحروف (isspace)
#include "semantics.h"   // تعريفات التحليل الدلالي

/* أعلام خاصة نخزنوها في Symbol->flags (ما تنطبعش في الجدول) */
#define SEM_HAS_INIT (1 << 28)   /* val/var متعرف مع قيمة أولية */
#define SEM_DEFAULTS (1 << 29)   /* دالة عندها معاملات بقيم افتراضية */

/* ----------------------------------------------------------------------
 *  حالة المحلل
 * -------------------------------------------------------------------- */
typedef struct Env { Symbol *head; struct Env *parent; } Env;   // نطاق محلي: رموزه ونطاق الأب

static Env        *env = NULL;           /* النطاقات المحلية (بلوكات ومعاملات) */
static Scope      *gscope = NULL;        /* نطاق الملف في جدول الرموز */
static const char *cur_class = NULL;     /* الكلاس اللي نزوروا في جسمه */
static Type       *cur_ret = NULL;       /* نوع الإرجاع المعلن للدالة */
static int         cur_ret_known = 0;    // هل نوع الإرجاع معروف
static int         fun_depth = 0;        // عمق تداخل الدوال
static int         loop_depth = 0;       // عمق تداخل الحلقات

#define MAX_NN 128                       /* معلومات smart cast: "x != null" */
static const char *nn_names[MAX_NN];     // أسماء المتغيرات المعروف أنها مش null
static int         nn_n = 0;             // عددها

static Type *visit(ASTNode *n);          // تصريح مسبق: الدالة اللي تزور العقد

/* ----------------------------------------------------------------------
 *  رسائل الأخطاء
 * -------------------------------------------------------------------- */
static void sem_error(int line, const char *fmt, ...) {   // طباعة خطأ دلالي
    va_list ap; va_start(ap, fmt);                        // نبدوا قراءة المعاملات
    fprintf(stderr, "Semantic Error (line %d): ", line);  // رأس الرسالة
    vfprintf(stderr, fmt, ap);                            // نص الرسالة
    fprintf(stderr, "\n");                                // سطر جديد
    va_end(ap);                                           // إنهاء القراءة
    semantic_errors++;                                    // زيادة عداد الأخطاء
}                                                         // نهاية الدالة

static void sem_warn(int line, const char *fmt, ...) {      // طباعة تحذير
    va_list ap; va_start(ap, fmt);                          // نبدوا قراءة المعاملات
    fprintf(stderr, "Semantic Warning (line %d): ", line);  // رأس الرسالة
    vfprintf(stderr, fmt, ap);                              // نص الرسالة
    fprintf(stderr, "\n");                                  // سطر جديد
    va_end(ap);                                             // إنهاء القراءة
    semantic_warnings++;                                    // زيادة عداد التحذيرات
}                                                           // نهاية الدالة

static const char *ts(Type *t, char *buf) {      /* buf لازم يكون 160 بايت على الأقل */
    buf[0] = '\0';                               // نص فاضي
    type_to_string(t, buf, 160);                 // كتابة النوع كنص
    return buf;                                  // إرجاعه
}                                                // نهاية الدالة

/* ----------------------------------------------------------------------
 *  دوال مساعدة للأنواع
 * -------------------------------------------------------------------- */
static Type *T(const char *name) { return create_base_type(name, NULL); }   // إنشاء نوع بسيط باسمه

static int is_base_named(const Type *t, const char *name) {                  // هل النوع اسمه كذا
    return t && t->kind == TYPE_BASE && t->name && strcmp(t->name, name) == 0;   // نوع أساسي ونفس الاسم
}                                                                            // نهاية الدالة
static int is_nullable(const Type *t) { return t && t->kind == TYPE_NULLABLE; }   // هل يقبل null
static Type *non_null(Type *t) { return is_nullable(t) ? t->inner : t; }          // نفس النوع بدون ?
static int is_nothing(const Type *t) { return is_base_named(t, "Nothing"); }      // هل هو Nothing

static int numeric_rank(const Type *t) {          // رتبة النوع العددي
    if (is_base_named(t, "Byte"))   return 1;     // أصغر رتبة
    if (is_base_named(t, "Short"))  return 2;     // Short
    if (is_base_named(t, "Int"))    return 3;     // Int
    if (is_base_named(t, "Long"))   return 4;     // Long
    if (is_base_named(t, "Float"))  return 5;     // Float
    if (is_base_named(t, "Double")) return 6;     // أكبر رتبة
    return 0;                                     // مش عددي
}                                                 // نهاية الدالة

int is_numeric_type(const Type *t) {                              // هل النوع عددي
    if (!t) return 0;                                             // مجهول
    if (t->kind == TYPE_NULLABLE) return is_numeric_type(t->inner);   // نفحصوا اللي داخل ?
    return numeric_rank(t) > 0;                                   // له رتبة
}                                                                 // نهاية الدالة

int is_boolean_type(const Type *t) {                              // هل النوع منطقي
    if (!t) return 0;                                             // مجهول
    if (t->kind == TYPE_NULLABLE) return is_boolean_type(t->inner);   // نفحصوا اللي داخل ?
    return is_base_named(t, "Boolean");                           // Boolean
}                                                                 // نهاية الدالة

static int is_integral(const Type *t) { int r = numeric_rank(t); return r >= 1 && r <= 4; }   // عدد صحيح

/* أنواع قيمية نهائية: ما يقدرش نوع ثاني يكون نوع فرعي منها */
static int is_prim(const Type *t) {                                  // هل هو نوع أولي
    return t && t->kind == TYPE_BASE &&                              // نوع أساسي
           (numeric_rank(t) > 0 || is_base_named(t, "Boolean") ||    // عددي أو منطقي
            is_base_named(t, "Char") || is_base_named(t, "String") ||   // حرف أو نص
            is_base_named(t, "Unit"));                               // أو Unit
}                                                                    // نهاية الدالة

static int class_kind(SymbolKind k) {                             // هل الرمز نوع معرف
    return k == SYM_CLASS || k == SYM_INTERFACE || k == SYM_OBJECT;   // كلاس أو واجهة أو أوبجكت
}                                                                 // نهاية الدالة

static Symbol *class_symbol(const char *name) {       // رمز الكلاس بالاسم
    Symbol *s = name ? lookup_symbol(name) : NULL;    // البحث
    return (s && class_kind(s->kind)) ? s : NULL;     // نرجعوه لو كان نوع
}                                                     // نهاية الدالة

static int is_user_class(const char *name) {                       // هل الكلاس من تعريف المستخدم
    Symbol *s = class_symbol(name);                                // رمزه
    return s && s->scope && s->scope->kind != SCOPE_BUILTIN;       // مش مدمج
}                                                                  // نهاية الدالة

/* ----------------------------------------------------------------------
 *  تحليل نصوص الأنواع المخزنة في الشجرة ("Int", "String?", "List<Int>")
 * -------------------------------------------------------------------- */
static Type *parse_type_n(const char *s, size_t len) {          // تحويل نص بطول محدد إلى Type
    while (len && isspace((unsigned char)s[0])) { s++; len--; } // حذف المسافات من البداية
    while (len && isspace((unsigned char)s[len - 1])) len--;    // ومن النهاية
    if (!len) return NULL;                                      // نص فاضي
    if (s[len - 1] == '?') {                                    // ينتهي بـ ?
        Type *in = parse_type_n(s, len - 1);                    // النوع الداخلي
        return in ? create_nullable_type(in) : NULL;            // نعملوه nullable
    }                                                           // نهاية الشرط
    if (s[0] == '(') return NULL;                 /* أنواع الدوال: مجهولة */

    size_t lt = 0; int has = 0;                                 // مكان < وهل موجود
    for (size_t i = 0; i < len; i++) if (s[i] == '<') { lt = i; has = 1; break; }   // ندوروا على <

    char name[128];                                   // اسم النوع
    size_t nl = has ? lt : len;                       // طول الاسم
    if (nl >= sizeof name) nl = sizeof name - 1;      // حماية من التجاوز
    memcpy(name, s, nl); name[nl] = '\0';             // نسخ الاسم

    TypeList *args = NULL;                            // معاملات النوع
    if (has && s[len - 1] == '>') {                   // لو فيه <...>
        int depth = 0; size_t start = lt + 1;         // العمق وبداية المعامل
        for (size_t i = lt + 1; i + 1 < len; i++) {   // نمروا على الداخل
            if (s[i] == '<') depth++;                 // دخول مستوى
            else if (s[i] == '>') depth--;            // خروج من مستوى
            else if (s[i] == ',' && depth == 0) {     // فاصلة في المستوى الأول
                args = typelist_append(args, parse_type_n(s + start, i - start));   // إضافة المعامل
                start = i + 1;                        // بداية التالي
            }                                         // نهاية الشرط
        }                                             // نهاية الحلقة
        args = typelist_append(args, parse_type_n(s + start, len - 1 - start));     // المعامل الأخير
    }                                                 // نهاية الشرط
    return create_base_type(name, args);              // النوع النهائي
}                                                     // نهاية الدالة

static Type *parse_type(const char *s) { return s ? parse_type_n(s, strlen(s)) : NULL; }   // تحويل نص كامل

/* الشجرة تخزن نوع is / as يا في type_name يا في name */
static const char *type_operand_name(ASTNode *n) {   // اسم النوع في is / as
    if (!n) return NULL;                             // عقدة فارغة
    return n->type_name ? n->type_name : n->name;    // الموجود منهم
}                                                    // نهاية الدالة

/* ----------------------------------------------------------------------
 *  علاقة النوع الفرعي (spec ch.2.3 مبسطة: بدون variance ولا وراثة المستخدم)
 *  NULL (نوع مجهول) يتوافق مع كل شي، باش خطأ واحد ما يولدش أخطاء متتالية.
 * -------------------------------------------------------------------- */
static const char *builtin_super(const char *n) {   // الأب المباشر لنوع مدمج
    static const char *tbl[][2] = {                 // جدول (ابن، أب)
        {"MutableList", "List"}, {"MutableSet", "Set"}, {"MutableMap", "Map"},   // المجموعات
        {"RuntimeException", "Exception"}, {"IllegalArgumentException", "RuntimeException"},   // الاستثناءات
        {"IllegalStateException", "RuntimeException"}, {"Exception", "Throwable"}   // وأصلها Throwable
    };                                              // نهاية الجدول
    for (unsigned i = 0; i < sizeof tbl / sizeof tbl[0]; i++)   // كل صف
        if (strcmp(tbl[i][0], n) == 0) return tbl[i][1];        // لقينا الأب
    return NULL;                                    // ما فيش
}                                                   // نهاية الدالة

static int subtype(Type *a, Type *b) {                // هل a نوع فرعي من b
    if (!a || !b) return 1;                           // المجهول مقبول
    if (b->kind == TYPE_FUNCTION || a->kind == TYPE_FUNCTION)   // أنواع الدوال
        return b->kind == a->kind || is_base_named(b, "Any") || is_nullable(b);   // مقارنة متساهلة

    if (is_nullable(a) && is_nothing(a->inner)) return is_nullable(b) || is_base_named(b, "Any?");   // null
    if (is_nullable(b)) return subtype(is_nullable(a) ? a->inner : a, b->inner);   // الهدف يقبل null
    if (is_nullable(a)) return 0;                 /* T? عمره ما يكون نوع فرعي من T */

    if (is_nothing(a)) return 1;                      // Nothing فرعي من الكل
    if (strcmp(a->name, b->name) == 0) return 1;      // نفس النوع
    if (strcmp(b->name, "Any") == 0) return 1;        // Any أبو الكل
    if (strcmp(b->name, "Number") == 0) return numeric_rank(a) > 0 || !class_symbol(a->name);   // Number
    if (strcmp(b->name, "Comparable") == 0) return 1; // متساهل مع Comparable

    /* اسم مجهول = غالباً type parameter، فنتساهلوا */
    if (!class_symbol(a->name) || !class_symbol(b->name)) return 1;

    for (const char *c = builtin_super(a->name); c; c = builtin_super(c))   // سلسلة الآباء
        if (strcmp(c, b->name) == 0) return 1;                              // لقينا b

    if (is_prim(a) || is_prim(b)) return 0;           // الأنواع الأولية ما تتوافقش
    if (is_user_class(a->name) || is_user_class(b->name)) return 1;  /* الوراثة مش معروفة */
    return 0;                                         // غير ذلك لا
}                                                     // نهاية الدالة

int are_types_compatible(Type *expected, Type *actual) { return subtype(actual, expected); }   // توافق المتوقع والفعلي

static int is_int_lit(ASTNode *e, long long *v) {     // هل التعبير رقم صحيح حرفي
    if (!e) return 0;                                 // فارغ
    if (e->type == NODE_INT_LITERAL && !e->type_name) { *v = e->int_val; return 1; }   // رقم مباشر
    if (e->type == NODE_UNARY_EXPR && e->name && strcmp(e->name, "-") == 0 &&   // أو سالب
        e->child_count > 0 && e->children[0]->type == NODE_INT_LITERAL && !e->children[0]->type_name) {   // رقم
        *v = -e->children[0]->int_val; return 1;      // قيمته بالسالب
    }                                                 // نهاية الشرط
    return 0;                                         // مش رقم حرفي
}                                                     // نهاية الدالة

/* الأرقام الحرفية (ILT, spec 2.1.10) تقدر تهيئ Byte / Short / Long */
static int assignable(Type *expected, ASTNode *e, Type *actual) {   // هل يصح الإسناد
    if (subtype(actual, expected)) return 1;          // متوافق مباشرة
    long long v;                                      // قيمة الرقم
    if (is_int_lit(e, &v)) {                          // لو رقم حرفي
        Type *x = non_null(expected);                 // النوع المطلوب
        if (is_base_named(x, "Long")) return 1;       // Long يقبله
        if (is_base_named(x, "Short")) return v >= -32768 && v <= 32767;   // ضمن مدى Short
        if (is_base_named(x, "Byte"))  return v >= -128 && v <= 127;       // ضمن مدى Byte
    }                                                 // نهاية الشرط
    return 0;                                         // ما يصحش
}                                                     // نهاية الدالة

static Type *lub(Type *a, Type *b) {                  // أقرب أب مشترك
    if (!a || !b) return NULL;                        // مجهول
    if (subtype(a, b)) return b;                      // b يغطي a
    if (subtype(b, a)) return a;                      // a يغطي b
    return (is_nullable(a) || is_nullable(b)) ? create_nullable_type(T("Any")) : T("Any");   // Any أو Any?
}                                                     // نهاية الدالة

/* ----------------------------------------------------------------------
 *  النطاقات المحلية
 * -------------------------------------------------------------------- */
static void push_env(void) {                              // فتح نطاق
    Env *e = (Env *)calloc(1, sizeof(Env));               // حجز ذاكرة
    if (!e) { fprintf(stderr, "Fatal: out of memory\n"); exit(1); }   // فشل الحجز
    e->parent = env; env = e;                             // يصبح الحالي
}                                                         // نهاية الدالة

static void pop_env(void) {                     // إغلاق نطاق
    if (!env) return;                           // ما فيش نطاق
    Env *e = env; env = e->parent; free(e);      /* الرموز نخلوها (رخيصة) */
}                                               // نهاية الدالة

static void kill_nonnull(const char *name) {    // إلغاء معلومة "مش null"
    for (int i = 0; i < nn_n; i++)              // كل المعلومات
        if (nn_names[i] && strcmp(nn_names[i], name) == 0) nn_names[i] = "";   // مسح الاسم
}                                               // نهاية الدالة
static void mark_nonnull(const char *name) { if (name && nn_n < MAX_NN) nn_names[nn_n++] = name; }   // تسجيلها
static int  is_nonnull(const char *name) {      // هل معروف أنه مش null
    for (int i = 0; i < nn_n; i++) if (strcmp(nn_names[i], name) == 0) return 1;   // لقيناه
    return 0;                                   // لا
}                                               // نهاية الدالة

static Symbol *declare_local(const char *name, Type *type, SymbolKind kind, int flags, int line) {   // متغير محلي
    Symbol *s = create_symbol(name, type, kind, flags);   // إنشاء الرمز
    s->line = line;                                 // سطره
    s->next = env ? env->head : NULL;               // يأشر على الرأس القديم
    if (env) env->head = s;                         // ويصبح الرأس
    kill_nonnull(name);                             // الاسم الجديد يلغي المعلومة القديمة
    return s;                                       // إرجاعه
}                                                   // نهاية الدالة

static Symbol *lookup_local(const char *name) {     // بحث في النطاقات المحلية
    for (Env *e = env; e; e = e->parent)            // من الداخل للخارج
        for (Symbol *s = e->head; s; s = s->next)   // كل رمز
            if (s->kind != SYM_FUNCTION && strcmp(s->name, name) == 0) return s;   // متغير بنفس الاسم
    return NULL;                                    // مش موجود
}                                                   // نهاية الدالة

static Symbol *scope_find(Scope *sc, const char *name, int want_fun) {   // بحث في نطاق واحد
    if (!sc) return NULL;                           // ما فيش نطاق
    for (Symbol *s = sc->head; s; s = s->next)      // كل رمز
        if (strcmp(s->name, name) == 0 && ((s->kind == SYM_FUNCTION) == want_fun)) return s;   // دالة أو متغير حسب الطلب
    return NULL;                                    // مش موجود
}                                                   // نهاية الدالة

/* نطاق جسم كلاس / أوبجكت / واجهة (ابن لنطاق الملف) */
static Scope *find_class_scope(const char *name) {
    Symbol *c = class_symbol(name);                 // رمز الكلاس
    if (!c || !c->scope) return NULL;               // مش موجود
    /* الكلاس له نطاق باني وداخله نطاق الجسم،
       أما الأوبجكت والواجهة فلهم نطاق الجسم مباشرة */
    for (Scope *s = c->scope->first_child; s; s = s->next_sibling) {   // نطاقات الأبناء
        if (s->kind == SCOPE_CLASS && strcmp(s->name, name) == 0) return s;   // الجسم مباشرة
        if (s->kind == SCOPE_CTOR && strcmp(s->name, name) == 0)       // نطاق الباني
            for (Scope *t = s->first_child; t; t = t->next_sibling)    // داخله
                if (t->kind == SCOPE_CLASS && strcmp(t->name, name) == 0) return t;   // الجسم
    }                                               // نهاية الحلقة
    return NULL;                                    // مش موجود
}                                                   // نهاية الدالة

/* محلي، ثم أعضاء الكلاس الحالي، ثم نطاق الملف، ثم المدمج */
static Symbol *find_symbol(const char *name) {
    Symbol *s = lookup_local(name);                 // المحلي أولاً
    if (s) return s;                                // لقيناه
    if (cur_class) {                                // لو داخل كلاس
        s = scope_find(find_class_scope(cur_class), name, 0);   // أعضاءه
        if (s) return s;                            // لقيناه
    }                                               // نهاية الشرط
    return lookup_symbol(name);                     // جدول الرموز
}                                                   // نهاية الدالة

/* ----------------------------------------------------------------------
 *  Smart casts (spec 14.1، جزء صغير: x != null / x == null)
 * -------------------------------------------------------------------- */
static void extract_facts(ASTNode *c, int positive) {   // استخراج المعلومات من شرط
    if (!c) return;                                     // ما فيش شرط
    if (c->type == NODE_UNARY_EXPR && c->name && strcmp(c->name, "!") == 0 && c->child_count) {   // نفي
        extract_facts(c->children[0], !positive); return;   // نعكسوا المعنى
    }                                                   // نهاية الشرط
    if (c->type != NODE_BINARY_EXPR || !c->name || c->child_count < 2) return;   // يهمنا الثنائي بس
    const char *op = c->name;                           // العملية
    ASTNode *a = c->children[0], *b = c->children[1];   // الطرفين

    if (strcmp(op, "&&") == 0) { if (positive)  { extract_facts(a, 1); extract_facts(b, 1); } return; }   // الاثنين صح
    if (strcmp(op, "||") == 0) { if (!positive) { extract_facts(a, 0); extract_facts(b, 0); } return; }   // الاثنين خطأ

    int eq = !strcmp(op, "==") || !strcmp(op, "===");   // مساواة
    int ne = !strcmp(op, "!=") || !strcmp(op, "!==");   // عدم مساواة
    if (!eq && !ne) return;                             // غير ذلك ما يهمناش

    ASTNode *id = NULL;                                 // المتغير المقارن
    if (b->type == NODE_NULL_LITERAL && a->type == NODE_IDENT_EXPR) id = a;        // x مع null
    else if (a->type == NODE_NULL_LITERAL && b->type == NODE_IDENT_EXPR) id = b;   // null مع x
    if (id && id->name && ((ne && positive) || (eq && !positive))) mark_nonnull(id->name);   // x مش null
}                                                       // نهاية الدالة

/* هل التنفيذ عمره ما يكمل بعد الجملة؟ (return / throw / ...) */
static int always_jumps(ASTNode *n, int include_loop_jumps) {
    if (!n) return 0;                                   // فارغ
    switch (n->type) {                                  // حسب النوع
    case NODE_RETURN_STMT: case NODE_THROW_STMT: return 1;   // دائماً يقفز
    case NODE_BREAK_STMT: case NODE_CONTINUE_STMT: return include_loop_jumps;   // حسب الطلب
    case NODE_BLOCK: case NODE_STMT_LIST: case NODE_EXPR_STMT:   // مجموعة جمل
        for (size_t i = 0; i < n->child_count; i++)              // كل جملة
            if (always_jumps(n->children[i], include_loop_jumps)) return 1;   // وحدة تقفز تكفي
        return 0;                                                // ولا وحدة
    case NODE_IF_STMT:                                           // if
        if (n->name && !strcmp(n->name, "when")) return 0;       // when ما نفحصوهاش
        return n->child_count > 2 && always_jumps(n->children[1], include_loop_jumps)   // لازم الفرعين
                                  && always_jumps(n->children[2], include_loop_jumps);  // يقفزوا
    case NODE_WHILE_STMT:                                        // while
        return n->child_count > 0 && n->children[0]->type == NODE_BOOL_LITERAL && n->children[0]->int_val;   // while(true)
    case NODE_TRY_STMT: {                                        // try
        /* الأبناء: بلوك try، ثم [قائمة catch]، ثم [بلوك finally] */
        if (n->child_count && n->children[n->child_count - 1]->name &&        // لو الأخير
            !strcmp(n->children[n->child_count - 1]->name, "finally") &&      // finally
            always_jumps(n->children[n->child_count - 1], include_loop_jumps)) return 1;   // ويقفز
        if (!n->child_count || !always_jumps(n->children[0], include_loop_jumps)) return 0;   // try نفسه لازم يقفز
        for (size_t i = 1; i < n->child_count; i++)                           // الباقي
            if (n->children[i]->type == NODE_STMT_LIST)                       // قائمة catch
                for (size_t j = 0; j < n->children[i]->child_count; j++)      // كل catch
                    if (!always_jumps(n->children[i]->children[j], include_loop_jumps)) return 0;   // لازم يقفز
        return 1;                                                // الكل يقفز
    }                                                            // نهاية try
    case NODE_CATCH_CLAUSE:                                      // catch
        for (size_t i = 0; i < n->child_count; i++)              // جسمه
            if (always_jumps(n->children[i], include_loop_jumps)) return 1;   // يقفز
        return 0;                                                // ما يقفزش
    default: return 0;                                           // باقي العقد
    }                                                            // نهاية switch
}                                                                // نهاية الدالة

/* ----------------------------------------------------------------------
 *  العمليات
 * -------------------------------------------------------------------- */
static void require_bool(Type *t, int line, const char *what) {   // الشرط لازم Boolean
    if (!t || is_nothing(t)) return;                              // مجهول: نسكتوا
    if (is_nullable(t) || (is_prim(t) && !is_base_named(t, "Boolean"))) {   // نوع غلط
        char b[160];                                              // مخزن
        sem_error(line, "condition of '%s' must be Boolean, but found '%s'.", what, ts(t, b));   // خطأ
    }                                                             // نهاية الشرط
}                                                                 // نهاية الدالة

static Type *range_type(Type *l, Type *r, int line) {   // نوع المدى a..b
    Type *a = non_null(l), *b = non_null(r);            // الطرفين
    if (!a || !b) return NULL;                          // مجهول
    if (is_base_named(a, "Char") && is_base_named(b, "Char")) return T("CharRange");   // مدى حروف
    if (is_integral(a) && is_integral(b))               // أعداد صحيحة
        return (numeric_rank(a) == 4 || numeric_rank(b) == 4) ? T("LongRange") : T("IntRange");   // Long أو Int
    if (numeric_rank(a) && numeric_rank(b)) return T("ClosedRange");   // أعداد عشرية
    if (is_prim(a) && is_prim(b)) {                     // أنواع أولية ما تنفعش
        char x[160], y[160];                            // مخازن
        sem_error(line, "operator '..' cannot be applied to '%s' and '%s'.", ts(l, x), ts(r, y));   // خطأ
    }                                                   // نهاية الشرط
    return NULL;                                        // مجهول
}                                                       // نهاية الدالة

/* نوع ناتج  l <op> r  للعمليات + - * / %  (NULL = مجهول / عملية مستخدم) */
static Type *arith_result(const char *op, Type *l, Type *r, int line) {
    if (!l || !r) {                                     // طرف مجهول
        Type *o = l ? l : r;                            // الطرف المعروف
        if (o && !strcmp(op, "+") && is_base_named(non_null(o), "String")) return T("String");   // دمج نص
        return NULL;                                    // مجهول
    }                                                   // نهاية الشرط
    char x[160], y[160];                                // مخازن
    if (!strcmp(op, "+") && is_base_named(non_null(l), "String")) return T("String");   // نص + أي شي

    Type *a = non_null(l), *b = non_null(r);            // بدون ?
    int ra = numeric_rank(a), rb = numeric_rank(b);     // الرتب

    if (ra && rb) {                                     // عددين
        if (is_nullable(l) || is_nullable(r)) {         // واحد يقبل null
            sem_error(line, "operator '%s' cannot be applied to nullable operand ('%s', '%s'); use ?. , ?: or !!.",   // خطأ
                      op, ts(l, x), ts(r, y));
            return NULL;                                // ما نكملوش
        }                                               // نهاية الشرط
        int m = ra > rb ? ra : rb;                      // الرتبة الأكبر
        if (m < 3) m = 3;                               /* Byte/Short يترقوا لـ Int */
        static const char *names[] = {"", "", "", "Int", "Long", "Float", "Double"};   // أسماء الرتب
        return T(names[m]);                             // نوع الناتج
    }                                                   // نهاية العددي
    if (is_base_named(a, "Char") && !is_nullable(l)) {  // الأيسر حرف
        if (rb == 3 && (!strcmp(op, "+") || !strcmp(op, "-"))) return T("Char");   // حرف ± رقم
        if (is_base_named(b, "Char") && !strcmp(op, "-")) return T("Int");         // حرف - حرف
    }                                                   // نهاية الشرط
    /* كلاسات المستخدم والمجموعات ممكن تعرف العملية بنفسها، فما نخمنوش */
    if (!is_prim(a) || !is_prim(b)) return NULL;
    sem_error(line, "operator '%s' cannot be applied to '%s' and '%s'.", op, ts(l, x), ts(r, y));   // خطأ
    return NULL;                                        // مجهول
}                                                       // نهاية الدالة

static Type *check_binary(ASTNode *n) {                 // فحص تعبير ثنائي
    const char *op = n->name ? n->name : "";            // العملية
    if (n->child_count < 2) return NULL;                // ناقص
    ASTNode *ca = n->children[0], *cb = n->children[1]; // الطرفين
    char x[160], y[160];                                // مخازن

    if (!strcmp(op, "&&") || !strcmp(op, "||")) {       // عملية منطقية
        Type *l = visit(ca);                            // الأيسر
        int save = nn_n;                                // حفظ المعلومات
        extract_facts(ca, !strcmp(op, "&&") ? 1 : 0);   // معلومات الأيسر تنفع في الأيمن
        Type *r = visit(cb);                            // الأيمن
        nn_n = save;                                    // استرجاعها
        require_bool(l, n->line, op);                   // الأيسر منطقي
        require_bool(r, n->line, op);                   // والأيمن منطقي
        return T("Boolean");                            // الناتج
    }                                                   // نهاية الشرط
    if (!strcmp(op, "is") || !strcmp(op, "!is")) {      // فحص النوع
        visit(ca);                                      // القيمة
        return T("Boolean");                            // الناتج منطقي
    }                                                   // نهاية الشرط
    if (!strcmp(op, "as") || !strcmp(op, "as?")) {      // تحويل النوع
        visit(ca);                                      // القيمة
        Type *t = parse_type(type_operand_name(cb));    // النوع الهدف
        if (t && !strcmp(op, "as?")) return create_nullable_type(t);   // as? ترجع T?
        return t;                                       // as ترجع T
    }                                                   // نهاية الشرط

    Type *l = visit(ca);                                // نوع الأيسر
    Type *r = visit(cb);                                // نوع الأيمن

    if (!strcmp(op, "?:")) {                            // elvis
        if (l && !is_nullable(l) && !is_nothing(l))     // الأيسر عمره ما يكون null
            sem_warn(n->line, "elvis operator (?:) is useless: left side has non-null type '%s'.", ts(l, x));   // تحذير
        if (!l || !r) return NULL;                      // مجهول
        Type *nl = non_null(l);                         // الأيسر بدون ?
        if (is_nothing(r)) return nl;                   // الأيمن return أو throw
        return lub(nl, r);                              // الأب المشترك
    }                                                   // نهاية elvis
    if (!strcmp(op, "in") || !strcmp(op, "!in")) return T("Boolean");               // in منطقي
    if (!strcmp(op, "..") || !strcmp(op, "..<")) return range_type(l, r, n->line);  // مدى

    if (!strcmp(op, "+") || !strcmp(op, "-") || !strcmp(op, "*") ||   // عمليات حسابية
        !strcmp(op, "/") || !strcmp(op, "%"))                         // كلها
        return arith_result(op, l, r, n->line);                       // نحسبوا النوع

    if (!strcmp(op, "<") || !strcmp(op, ">") || !strcmp(op, "<=") || !strcmp(op, ">=")) {   // مقارنة ترتيب
        if (l && r) {                                   // الاثنين معروفين
            Type *a = non_null(l), *b = non_null(r);    // بدون ?
            int both_num = numeric_rank(a) && numeric_rank(b);   // عددين
            int same_cmp = is_prim(a) && is_prim(b) && !strcmp(a->name, b->name) &&   // نفس النوع
                           (is_base_named(a, "String") || is_base_named(a, "Char"));  // نص أو حرف
            if ((both_num || same_cmp) && (is_nullable(l) || is_nullable(r)))         // يقبل null
                sem_error(n->line, "operator '%s' cannot be applied to nullable operand ('%s', '%s').", op, ts(l, x), ts(r, y));   // خطأ
            else if (!both_num && !same_cmp && is_prim(a) && is_prim(b))              // أنواع ما تتقارنش
                sem_error(n->line, "operator '%s' cannot be applied to '%s' and '%s'.", op, ts(l, x), ts(r, y));   // خطأ
        }                                               // نهاية الشرط
        return T("Boolean");                            // الناتج منطقي
    }                                                   // نهاية المقارنة

    if (!strcmp(op, "==") || !strcmp(op, "!=") || !strcmp(op, "===") || !strcmp(op, "!==")) {   // مساواة
        if (l && r) {                                   // الاثنين معروفين
            Type *a = non_null(l), *b = non_null(r);    // بدون ?
            long long v;                                // قيمة رقم
            int lit_ok = (is_int_lit(ca, &v) && is_integral(b)) || (is_int_lit(cb, &v) && is_integral(a));   // رقم مع صحيح
            if (!lit_ok && is_prim(a) && is_prim(b) && strcmp(a->name, b->name) != 0)   // نوعين مختلفين
                sem_error(n->line, "operator '%s' cannot be applied to '%s' and '%s' (types are unrelated).", op, ts(l, x), ts(r, y));   // خطأ
        }                                               // نهاية الشرط
        return T("Boolean");                            // الناتج منطقي
    }                                                   // نهاية المساواة
    return NULL;                                        // عملية غير معروفة
}                                                       // نهاية الدالة

/* ----------------------------------------------------------------------
 *  الاستدعاءات واختيار النسخة المناسبة (spec ch.11 مبسط)
 * -------------------------------------------------------------------- */
#define MAX_CAND 32   // أقصى عدد دوال مرشحة

static int collect_in_scope(Scope *sc, const char *name, Symbol **out, int n) {   // جمع دوال من نطاق
    if (!sc) return n;                                       // ما فيش نطاق
    for (Symbol *s = sc->head; s && n < MAX_CAND; s = s->next)   // كل رمز
        if (s->kind == SYM_FUNCTION && strcmp(s->name, name) == 0) out[n++] = s;   // دالة بنفس الاسم
    return n;                                                // العدد
}                                                            // نهاية الدالة

/* أقرب مستوى فيه دالة بهذا الاسم هو اللي يغلب (shadowing) */
static int collect_funs(const char *name, Symbol **out) {
    int n = 0;                                               // العداد
    for (Env *e = env; e && !n; e = e->parent)               // الدوال المحلية
        for (Symbol *s = e->head; s && n < MAX_CAND; s = s->next)   // كل رمز
            if (s->kind == SYM_FUNCTION && strcmp(s->name, name) == 0) out[n++] = s;   // إضافتها
    if (!n && cur_class) n = collect_in_scope(find_class_scope(cur_class), name, out, n);   // ميثودز الكلاس
    for (Scope *sc = gscope; sc && !n; sc = sc->parent) n = collect_in_scope(sc, name, out, n);   // الملف والمدمج
    return n;                                                // العدد
}                                                            // نهاية الدالة

static int param_count(Symbol *f, int *vararg) {             // عدد معاملات الدالة
    int np = 0; *vararg = 0;                                 // تصفير
    for (Symbol *p = f->params; p; p = p->next) { np++; if (p->flags & MODF_VARARG) *vararg = 1; }   // عد وفحص vararg
    return np;                                               // العدد
}                                                            // نهاية الدالة

static int arity_ok(Symbol *f, int na) {                     // هل عدد المعاملات مقبول
    int va; int np = param_count(f, &va);                    // المطلوب
    if (va) return na >= np - 1;                             // vararg يقبل أي زيادة
    if (na > np) return 0;                                   // أكثر من اللازم
    if (na < np && !(f->flags & SEM_DEFAULTS)) return 0;     // ناقص وما فيش افتراضي
    return 1;                                                // مقبول
}                                                            // نهاية الدالة

static int args_ok(Symbol *f, Type **at, ASTNode **an, int na, int *bad) {   // هل أنواع المعاملات مقبولة
    Symbol *p = f->params;                                   // أول معامل
    for (int i = 0; i < na; i++) {                           // كل قيمة ممررة
        if (!p) return 1;                                    // خلصوا المعاملات
        if (!assignable(p->type, an[i], at[i])) { *bad = i; return 0; }   // نوع غلط: نحفظوا مكانه
        if (!(p->flags & MODF_VARARG)) p = p->next;          // vararg يقعد مكانه
    }                                                        // نهاية الحلقة
    return 1;                                                // الكل صح
}                                                            // نهاية الدالة

static int int_pref(Type *t) {                  // أفضلية الأنواع الصحيحة
    t = non_null(t);                            // بدون ?
    if (is_base_named(t, "Int")) return 4;      // Int الأفضل
    if (is_base_named(t, "Short")) return 3;    // Short
    if (is_base_named(t, "Byte")) return 2;     // Byte
    if (is_base_named(t, "Long")) return 1;     // Long
    return 0;                                   // مش صحيح
}                                               // نهاية الدالة

/* a محددة زي b أو أكثر لو كل نوع معامل في a يناسب b */
static int more_specific(Symbol *a, Symbol *b) {
    Symbol *pa = a->params, *pb = b->params;                 // المعاملات
    for (; pa && pb; pa = pa->next, pb = pb->next) {         // زوج زوج
        if (subtype(pa->type, pb->type)) continue;           // مناسب
        if (int_pref(pa->type) && int_pref(pb->type) && int_pref(pa->type) >= int_pref(pb->type)) continue;   // أفضلية رقمية
        return 0;                                            // مش أكثر تحديداً
    }                                                        // نهاية الحلقة
    return 1;                                                // نعم
}                                                            // نهاية الدالة

static Type *resolve_call(const char *name, Symbol **c, int nc, Type **at, ASTNode **an, int na, int line) {   // اختيار الدالة
    char x[160], y[160];                                     // مخازن

    int all_builtin = 1;                                     // هل الكل مدمج
    for (int i = 0; i < nc; i++)                             // كل مرشحة
        if (!(c[i]->scope && c[i]->scope->kind == SCOPE_BUILTIN)) all_builtin = 0;   // فيه دالة مستخدم
    if (all_builtin) return NULL;                 /* println و listOf: توقيعها مش معروف */

    Symbol *app[MAX_CAND]; int nap = 0;                      // الدوال المناسبة
    int bad_idx = -1, arity_fail = 0;                        // معلومات الفشل
    for (int i = 0; i < nc; i++) {                           // كل مرشحة
        if (!arity_ok(c[i], na)) { arity_fail++; continue; } // العدد ما يناسبش
        int bad = -1;                                        // مكان الخطأ
        if (args_ok(c[i], at, an, na, &bad)) app[nap++] = c[i];   // مناسبة
        else bad_idx = bad;                                  // نحفظوا المعامل الغلط
    }                                                        // نهاية الحلقة

    if (nap == 1) return app[0]->type;                       // وحدة بس: هي المطلوبة
    if (nap > 1) {                                           // أكثر من وحدة
        for (int i = 0; i < nap; i++) {                      // ندوروا الأكثر تحديداً
            int best = 1;                                    // نفترضوها الأفضل
            for (int j = 0; j < nap && best; j++)            // نقارنوها بالباقي
                if (i != j && !more_specific(app[i], app[j])) best = 0;   // مش الأفضل
            if (best) return app[i]->type;                   // لقيناها
        }                                                    // نهاية الحلقة
        sem_error(line, "overload resolution ambiguity for call to '%s' (%d applicable candidates).", name, nap);   // غموض
        return NULL;                                         // مجهول
    }                                                        // نهاية الشرط

    if (nc == 1) {                                           // مرشحة وحدة وفشلت
        int va; int np = param_count(c[0], &va);             // عدد معاملاتها
        if (arity_fail) {                                    // العدد غلط
            sem_error(line, "%s arguments in call to '%s' (expected %d, found %d).",   // خطأ
                      na > np ? "too many" : "too few", name, np, na);
        } else if (bad_idx >= 0) {                           // النوع غلط
            Symbol *p = c[0]->params;                        // المعاملات
            for (int k = 0; k < bad_idx && p && p->next; k++) p = p->next;   // نوصلوا للغلط
            sem_error(line, "type mismatch in argument %d of call to '%s': expected '%s' but found '%s'.",   // خطأ
                      bad_idx + 1, name, ts(p ? p->type : NULL, x), ts(at[bad_idx], y));
        }                                                    // نهاية الشرط
    } else {                                                 // عدة نسخ ولا وحدة تنفع
        sem_error(line, "none of the %d overloads of '%s' is applicable to this call.", nc, name);   // خطأ
    }                                                        // نهاية الشرط
    return NULL;                                             // مجهول
}                                                            // نهاية الدالة

static int is_safe_nav(ASTNode *n) {                         // هل الوصول بـ ?.
    return (n->type_name && strcmp(n->type_name, "?.") == 0) ||   // العلامة في type_name
           (n->str_val && strcmp(n->str_val, "?.") == 0);    // أو في str_val
}                                                            // نهاية الدالة

static void check_private(Symbol *m, const char *owner, int line) {   // فحص الوصول لعضو private
    if (m && (m->flags & MODF_PRIVATE) && (!cur_class || strcmp(cur_class, owner) != 0))   // من برا الكلاس
        sem_error(line, "cannot access '%s': it is private in '%s'.", m->name, owner);     // خطأ
}                                                            // نهاية الدالة

static void check_nullable_receiver(Type *ot, ASTNode *n, const char *member) {   // الوصول على كائن nullable
    if (is_nullable(ot) && !is_safe_nav(n)) {                // بدون ?.
        char b[160];                                         // مخزن
        sem_error(n->line, "only safe (?.) or non-null asserted (!!.) calls are allowed on a nullable receiver of type '%s' (member '%s').",   // خطأ
                  ts(ot, b), member);
    }                                                        // نهاية الشرط
}                                                            // نهاية الدالة

static Type *check_call(ASTNode *n) {                        // فحص استدعاء دالة
    if (n->child_count == 0) return NULL;                    // فارغ
    ASTNode *callee = n->children[0];                        // المستدعى
    ASTNode *args = (n->child_count > 1 && n->children[1]->type == NODE_ARG_LIST) ? n->children[1] : NULL;   // المعاملات
    int na = args ? (int)args->child_count : 0;              // عددها

    Type **at = (Type **)calloc(na ? na : 1, sizeof(Type *));          // أنواعها
    ASTNode **an = (ASTNode **)calloc(na ? na : 1, sizeof(ASTNode *)); // عقدها
    if (!at || !an) { fprintf(stderr, "Fatal: out of memory\n"); exit(1); }   // فشل الحجز

    Symbol *cands[MAX_CAND]; int nc = 0;                     // المرشحين
    const char *fname = NULL;                                // اسم الدالة
    Type *result = NULL;                                     // نوع الناتج
    int safe = 0;                                            // هل ?.
    Type *recv = NULL;                                       // نوع الكائن

    if (callee->type == NODE_MEMBER_EXPR && callee->child_count > 0) {   // obj.method
        recv = visit(callee->children[0]);                 /* الكائن أولاً (spec 8.21.4) */
        fname = callee->name;                                // اسم الميثود
        safe = is_safe_nav(callee);                          // وصول آمن؟
        if (recv) check_nullable_receiver(recv, callee, fname ? fname : "?");   // فحص null
    }                                                        // نهاية الشرط
    for (int i = 0; i < na; i++) { an[i] = args->children[i]; at[i] = visit(an[i]); }   // فحص المعاملات

    if (callee->type == NODE_IDENT_EXPR && callee->name) {   // استدعاء بالاسم
        fname = callee->name;                                // الاسم
        nc = collect_funs(fname, cands);                     // المرشحين
        if (nc) result = resolve_call(fname, cands, nc, at, an, na, n->line);   // اختيار الدالة
        else {                                               // مش دالة
            Symbol *s = find_symbol(fname);                  // يمكن كلاس
            if (s && (s->kind == SYM_CLASS)) result = T(fname);          /* استدعاء باني */
        }                                                    // نهاية الشرط
    } else if (callee->type == NODE_MEMBER_EXPR && fname && recv) {   // ميثود على كائن
        Type *base = non_null(recv);                         // نوع الكائن
        if (base && base->kind == TYPE_BASE && is_user_class(base->name)) {   // كلاس مستخدم
            Scope *cs = find_class_scope(base->name);        // نطاقه
            nc = collect_in_scope(cs, fname, cands, 0);      // ميثودزه
            if (nc) {                                        // لقينا
                result = resolve_call(fname, cands, nc, at, an, na, n->line);   // اختيار
                if (cands[0]) check_private(cands[0], base->name, n->line);     // فحص private
            }                                                      /* وإلا: يمكن extension */
        }                                                    // نهاية الشرط
        if (result && safe) result = create_nullable_type(result);   // ?. تخلي الناتج nullable
    } else if (callee->type != NODE_MEMBER_EXPR) {           // مستدعى من نوع ثاني
        visit(callee);                                       // نزوروه
    }                                                        // نهاية الشرط
    free(at); free(an);                                      // تحرير الذاكرة
    return result;                                           // نوع الناتج
}                                                            // نهاية الدالة

/* ----------------------------------------------------------------------
 *  الوصول للخصائص والفهرسة
 * -------------------------------------------------------------------- */
static Type *element_type_of(Type *t) {                 // نوع عنصر المجموعة
    Type *b = non_null(t);                              // بدون ?
    if (!b || b->kind != TYPE_BASE) return NULL;        // مش معروف
    if (is_base_named(b, "String")) return T("Char");   // عناصر النص حروف
    if (is_base_named(b, "IntArray")) return T("Int");  // IntArray أعداد
    if (b->type_args && b->type_args->type &&           // له معامل نوع
        (is_base_named(b, "Array") || is_base_named(b, "List") || is_base_named(b, "MutableList") ||   // مصفوفة أو قائمة
         is_base_named(b, "Set") || is_base_named(b, "MutableSet")))   // أو مجموعة
        return b->type_args->type;                      // نوع العنصر
    return NULL;                                        // مجهول
}                                                       // نهاية الدالة

static Type *check_member_ex(ASTNode *n, Type **owner_out) {   // فحص obj.prop ويرجع نوع المالك
    if (owner_out) *owner_out = NULL;                   // تصفير
    if (n->child_count == 0 || !n->name) return NULL;   // ناقص
    Type *ot = visit(n->children[0]);                   // نوع الكائن
    if (owner_out) *owner_out = ot;                     // إرجاعه
    if (!ot) return NULL;                               // مجهول
    check_nullable_receiver(ot, n, n->name);            // فحص null

    Type *base = non_null(ot);                          // بدون ?
    Type *res = NULL;                                   // الناتج
    if (base && base->kind == TYPE_BASE) {              // نوع أساسي
        if (is_user_class(base->name)) {                // كلاس مستخدم
            Symbol *m = scope_find(find_class_scope(base->name), n->name, 0);       // الخاصية
            if (m) { check_private(m, base->name, n->line); res = m->type; }        // فحص ونوع
        } else if (!strcmp(n->name, "length") && is_base_named(base, "String")) res = T("Int");   // طول النص
        else if (!strcmp(n->name, "size") && (is_base_named(base, "Array") || is_base_named(base, "IntArray") ||   // حجم
                 is_base_named(base, "List") || is_base_named(base, "MutableList") ||     // قوائم
                 is_base_named(base, "Set") || is_base_named(base, "Map"))) res = T("Int");   // ومجموعات
    }                                                   // نهاية الشرط
    if (res && is_safe_nav(n) && !is_nullable(res)) res = create_nullable_type(res);   // ?. تعطي T?
    return res;                                         // النوع
}                                                       // نهاية الدالة

static Type *check_member(ASTNode *n) { return check_member_ex(n, NULL); }   // نسخة بدون المالك

static Type *check_index(ASTNode *n) {                  // فحص arr[i]
    if (n->child_count < 2) return NULL;                // ناقص
    Type *at = visit(n->children[0]);                   // نوع المصفوفة
    Type *it = visit(n->children[1]);                   // نوع الفهرس
    char b[160];                                        // مخزن
    if (is_nullable(at))                                // تقبل null
        sem_error(n->line, "indexing a nullable receiver of type '%s' is not allowed.", ts(at, b));   // خطأ
    Type *base = non_null(at);                          // بدون ?
    int arrayish = base && (is_base_named(base, "Array") || is_base_named(base, "IntArray") ||   // تتفهرس برقم
                            is_base_named(base, "List") || is_base_named(base, "MutableList") ||
                            is_base_named(base, "String"));
    if (arrayish && it && !is_nothing(it) && !is_base_named(it, "Int"))   // الفهرس مش Int
        sem_error(n->line, "index must be of type Int but found '%s'.", ts(it, b));   // خطأ
    if (base && is_base_named(base, "Map") && base->type_args && base->type_args->next && base->type_args->next->type)   // Map
        return create_nullable_type(base->type_args->next->type);   // القيمة ممكن null
    return element_type_of(at);                         // نوع العنصر
}                                                       // نهاية الدالة

/* ----------------------------------------------------------------------
 *  الإسناد
 * -------------------------------------------------------------------- */
static void check_assignable_target(ASTNode *lhs, int line, Type *owner) {   // هل الهدف يقبل الإسناد
    if (lhs->type == NODE_IDENT_EXPR && lhs->name) {    // متغير
        Symbol *s = find_symbol(lhs->name);             // رمزه
        if (s && (s->kind == SYM_VAL || s->kind == SYM_PARAM) && (s->kind == SYM_PARAM || (s->flags & SEM_HAS_INIT)))   // ثابت
            sem_error(line, "%s '%s' cannot be reassigned.", s->kind == SYM_PARAM ? "parameter" : "val", lhs->name);    // خطأ
        else if (s && (s->kind == SYM_FUNCTION || class_kind(s->kind)))   // دالة أو كلاس
            sem_error(line, "'%s' is not a variable and cannot be assigned.", lhs->name);   // خطأ
    } else if (lhs->type == NODE_MEMBER_EXPR && lhs->child_count > 0 && lhs->name) {   // عضو كائن
        /* نوع المالك انحسب من قبل في check_member_ex */
        Type *base = non_null(owner);                   // نوع المالك
        if (base && base->kind == TYPE_BASE && is_user_class(base->name)) {   // كلاس مستخدم
            Symbol *m = scope_find(find_class_scope(base->name), lhs->name, 0);   // الخاصية
            if (m && m->kind == SYM_VAL && (m->flags & SEM_HAS_INIT))   // val
                sem_error(line, "val '%s' cannot be reassigned.", lhs->name);   // خطأ
        }                                               // نهاية الشرط
    } else if (lhs->type != NODE_INDEX_EXPR) {          // مش عنصر مصفوفة
        sem_error(line, "left side of the assignment is not assignable.");   // خطأ
    }                                                   // نهاية الشرط
}                                                       // نهاية الدالة

static Type *check_assign(ASTNode *n) {                 // فحص جملة الإسناد
    if (n->child_count < 2) return NULL;                // ناقص
    ASTNode *lhs = n->children[0], *rhs = n->children[1];   // الطرفين
    const char *op = n->name ? n->name : "=";           // العملية

    Type *owner = NULL;                                 // نوع المالك
    Type *lt = (lhs->type == NODE_MEMBER_EXPR) ? check_member_ex(lhs, &owner) : visit(lhs);   // نوع الأيسر
    Type *rt = visit(rhs);                              // نوع الأيمن
    check_assignable_target(lhs, n->line, owner);       // فحص الهدف

    char x[160], y[160];                                // مخازن
    if (!strcmp(op, "=")) {                             // إسناد عادي
        if (lt && rt && !assignable(lt, rhs, rt)) {     // نوع غير متوافق
            if (is_nullable(rt) && is_nothing(rt->inner))   // القيمة null
                sem_error(n->line, "null cannot be a value of non-null type '%s'.", ts(lt, x));   // خطأ
            else                                        // نوع ثاني
                sem_error(n->line, "type mismatch: inferred type is '%s' but '%s' was expected.", ts(rt, y), ts(lt, x));   // خطأ
        }                                               // نهاية الشرط
    } else if (lt && rt) {                              // إسناد مركب
        char bop[2] = { op[0], '\0' };                  // العملية الحسابية
        Type *res = arith_result(bop, lt, rt, n->line); // نوع الناتج
        if (res && !subtype(res, lt))                   // ما يتخزنش في الأيسر
            sem_error(n->line, "type mismatch: '%s' %s '%s' has type '%s' which is not assignable to '%s'.",   // خطأ
                      ts(lt, x), op, ts(rt, y), ts(res, x), ts(lt, y));
    }                                                   // نهاية الشرط
    if (lhs->type == NODE_IDENT_EXPR && lhs->name) kill_nonnull(lhs->name);   // القيمة تغيرت
    return NULL;                                        // الإسناد ما له نوع
}                                                       // نهاية الدالة

/* ----------------------------------------------------------------------
 *  التعريفات
 * -------------------------------------------------------------------- */
static int collect_params(ASTNode *fn, ASTNode **out, int max) {   // جمع معاملات الدالة
    int n = 0;                                          // العداد
    for (size_t i = 0; i < fn->child_count; i++) {      // أبناء الدالة
        ASTNode *c = fn->children[i];                   // الابن
        if (c->type == NODE_PARAM_LIST) {               // قائمة معاملات
            for (size_t j = 0; j < c->child_count && n < max; j++)           // محتواها
                if (c->children[j]->type == NODE_PARAM) out[n++] = c->children[j];   // معامل
        } else if (c->type == NODE_PARAM && n < max) out[n++] = c;   // معامل مباشر
    }                                                   // نهاية الحلقة
    return n;                                           // العدد
}                                                       // نهاية الدالة

static ASTNode *fun_body(ASTNode *fn) {                 // جسم الدالة
    ASTNode *body = NULL;                               // ما فيش مبدئياً
    for (size_t i = 0; i < fn->child_count; i++)        // الأبناء
        if (fn->children[i]->type != NODE_PARAM_LIST && fn->children[i]->type != NODE_PARAM)   // مش معاملات
            body = fn->children[i];                     // هذا الجسم
    return body;                                        // إرجاعه
}                                                       // نهاية الدالة

static void declare_local_fun(ASTNode *n) {             // تسجيل دالة محلية
    ASTNode *ps[64]; int np = collect_params(n, ps, 64);   // معاملاتها
    Symbol *params = NULL; int defaults = 0;            // رموز المعاملات
    for (int i = 0; i < np; i++) {                      // كل معامل
        Symbol *p = create_symbol(ps[i]->name ? ps[i]->name : "_", parse_type(ps[i]->type_name), SYM_PARAM, 0);   // رمزه
        if (ps[i]->int_val) defaults = 1;               // له قيمة افتراضية
        params = append_symbol(params, p);              // إضافته
    }                                                   // نهاية الحلقة
    Symbol *f = create_symbol(n->name, parse_type(n->type_name), SYM_FUNCTION, defaults ? SEM_DEFAULTS : 0);   // رمز الدالة
    f->params = params; f->line = n->line;              // معاملاتها وسطرها
    f->next = env ? env->head : NULL;                   // ربطها
    if (env) env->head = f;                             // في النطاق الحالي
}                                                       // نهاية الدالة

static void visit_fun(ASTNode *n) {                     // فحص دالة
    ASTNode *ps[64]; int np = collect_params(n, ps, 64);   // المعاملات
    ASTNode *body = fun_body(n);                        // الجسم

    if (fun_depth > 0 && n->name) declare_local_fun(n); // دالة داخل دالة

    Type *s_ret = cur_ret; int s_known = cur_ret_known, s_loop = loop_depth, s_nn = nn_n;   // حفظ الحالة
    push_env();                                         // نطاق جديد
    for (int i = 0; i < np; i++) {                      // المعاملات
        Type *pt = parse_type(ps[i]->type_name);        // نوعها
        if (ps[i]->name) declare_local(ps[i]->name, pt, SYM_PARAM, SEM_HAS_INIT, ps[i]->line);   // تسجيلها
    }                                                   // نهاية الحلقة

    Type *ret = parse_type(n->type_name);               // نوع الإرجاع
    int block_body = body && (body->type == NODE_BLOCK || body->type == NODE_STMT_LIST);   // جسم بلوك
    if (!ret && block_body) ret = T("Unit");            // الافتراضي Unit
    cur_ret = ret; cur_ret_known = (ret != NULL);       // اعتماده
    loop_depth = 0; fun_depth++;                        // دخلنا الدالة

    if (body) {                                         // لو فيه جسم
        Type *bt = visit(body);                         // فحصه
        if (block_body) {                               // بلوك
            if (ret && !is_base_named(ret, "Unit") && !is_nothing(ret) && !always_jumps(body, 0))   // بدون return
                sem_error(n->line, "function '%s' needs a 'return' (block body with non-Unit return type).",   // خطأ
                          n->name ? n->name : "?");
        } else if (ret && bt && !assignable(ret, body, bt)) {   // جسم تعبير نوعه غلط
            char a[160], b[160];                        // مخازن
            sem_error(n->line, "type mismatch: expression body has type '%s' but '%s' was expected.", ts(bt, a), ts(ret, b));   // خطأ
        }                                               // نهاية الشرط
    }                                                   // نهاية الجسم
    fun_depth--;                                        // خرجنا
    pop_env();                                          // إغلاق النطاق
    cur_ret = s_ret; cur_ret_known = s_known; loop_depth = s_loop; nn_n = s_nn;   // استرجاع الحالة
}                                                       // نهاية الدالة

static void visit_var_decl(ASTNode *n) {                // فحص تعريف متغير
    Type *declared = parse_type(n->type_name);          // النوع المكتوب
    Type *it = NULL;                                    // النوع المستنتج
    int has_init = n->child_count > 0;                  // هل له قيمة
    char a[160], b[160];                                // مخازن

    if (has_init) {                                     // فيه قيمة
        ASTNode *init = n->children[0];                 // القيمة
        it = visit(init);                               // نوعها
        if (declared && it && !assignable(declared, init, it)) {   // ما تتوافقش
            if (is_nullable(it) && is_nothing(it->inner))          // null
                sem_error(n->line, "null cannot be a value of non-null type '%s'.", ts(declared, a));   // خطأ
            else                                        // نوع ثاني
                sem_error(n->line, "type mismatch: inferred type is '%s' but '%s' was expected.", ts(it, a), ts(declared, b));   // خطأ
        }                                               // نهاية الشرط
    } else if (!declared) {                             // لا نوع ولا قيمة
        sem_error(n->line, "property '%s' must either have a type annotation or be initialized.", n->name ? n->name : "?");   // خطأ
    }                                                   // نهاية الشرط

    Type *final_type = declared ? declared : it;        // النوع النهائي
    if (!n->name) return;                               // بدون اسم

    if (fun_depth > 0) {                                   /* متغير محلي */
        SymbolKind k = (n->is_mutable == 0) ? SYM_VAL : SYM_VAR;   // val أو var
        declare_local(n->name, final_type, k, has_init ? SEM_HAS_INIT : 0, n->line);   // تسجيله
    } else {                                               /* عام أو عضو كلاس */
        Scope *sc = cur_class ? find_class_scope(cur_class) : gscope;   // نطاقه
        Symbol *s = scope_find(sc, n->name, 0);         // رمزه
        if (s && !s->type) s->type = final_type;           /* نعبوا النوع المستنتج */
    }                                                   // نهاية الشرط
}                                                       // نهاية الدالة

static void visit_classifier(ASTNode *n) {              // فحص كلاس أو واجهة أو أوبجكت
    const char *s_class = cur_class; int s_fun = fun_depth, s_loop = loop_depth, s_nn = nn_n;   // حفظ الحالة
    Type *s_ret = cur_ret; int s_known = cur_ret_known; // حفظ نوع الإرجاع
    cur_class = n->name; fun_depth = 0; loop_depth = 0; // سياق الكلاس
    push_env();                                         // نطاق جديد

    /* معاملات الباني العادية (بدون val/var) موجودة في نطاق الباني */
    Symbol *csym = class_symbol(n->name);               // رمز الكلاس
    if (csym && csym->scope)                            // موجود
        for (Scope *sc = csym->scope->first_child; sc; sc = sc->next_sibling)   // النطاقات
            if (sc->kind == SCOPE_CTOR && strcmp(sc->name, n->name) == 0)       // نطاق الباني
                for (Symbol *p = sc->head; p; p = p->next)                      // رموزه
                    if (p->kind == SYM_PARAM) declare_local(p->name, p->type, SYM_PARAM, SEM_HAS_INIT, p->line);   // تسجيلها
    for (size_t i = 0; i < n->child_count; i++) visit(n->children[i]);          // فحص الجسم

    pop_env();                                          // إغلاق النطاق
    cur_class = s_class; fun_depth = s_fun; loop_depth = s_loop; nn_n = s_nn;   // استرجاع
    cur_ret = s_ret; cur_ret_known = s_known;           // استرجاع نوع الإرجاع
}                                                       // نهاية الدالة

/* الـ parser يمثل when كعقدة NODE_IF_STMT باسم "when":
 *   الأبناء = [الموضوع]  +  STMT_LIST فيها الفروع
 *   الفرع   = BLOCK{ ARG_LIST(الشروط), الجسم }  أو  BLOCK باسم "else"{ الجسم } */
static Type *check_when(ASTNode *n) {
    ASTNode *subject = NULL, *entries = NULL;           // الموضوع والفروع
    if (n->child_count >= 2) { subject = n->children[0]; entries = n->children[1]; }   // فيه موضوع
    else if (n->child_count == 1) entries = n->children[0];   // بدونه

    Type *st = subject ? visit(subject) : NULL;         // نوع الموضوع
    Type *res = NULL; int first = 1, has_else = 0;      // الناتج
    char x[160], y[160];                                // مخازن

    for (size_t i = 0; entries && i < entries->child_count; i++) {   // كل فرع
        ASTNode *e = entries->children[i], *conds = NULL, *body = NULL;   // أجزاؤه
        if (e->name && !strcmp(e->name, "else")) { has_else = 1; body = e->child_count ? e->children[0] : NULL; }   // else
        else {                                          // فرع عادي
            if (e->child_count > 0) conds = e->children[0];   // الشروط
            if (e->child_count > 1) body = e->children[1];    // الجسم
        }                                               // نهاية الشرط
        int save = nn_n;                                // حفظ المعلومات
        for (size_t k = 0; conds && conds->type == NODE_ARG_LIST && k < conds->child_count; k++) {   // كل شرط
            ASTNode *cn = conds->children[k];           // الشرط
            Type *ct = visit(cn);                       // نوعه
            if (!subject) { require_bool(ct, cn->line, "when"); continue; }   // لازم منطقي
            if (st && ct) {                             // الاثنين معروفين
                Type *a = non_null(st), *b = non_null(ct);   // بدون ?
                long long v;                            // قيمة رقم
                int lit_ok = is_int_lit(cn, &v) && is_integral(a);   // رقم مع موضوع صحيح
                if (!lit_ok && is_prim(a) && is_prim(b) && strcmp(a->name, b->name) != 0)   // ما يتوافقوش
                    sem_error(cn->line, "when condition of type '%s' is incompatible with the subject of type '%s'.",   // خطأ
                              ts(ct, x), ts(st, y));
            }                                           // نهاية الشرط
        }                                               // نهاية الشروط
        Type *bt = body ? visit(body) : NULL;           // نوع الجسم
        nn_n = save;                                    // استرجاع
        res = first ? bt : lub(res, bt);                // الأب المشترك
        first = 0;                                      // مش الأول
    }                                                   // نهاية الفروع
    return has_else ? res : T("Unit");                  // بدون else نوعها Unit
}                                                       // نهاية الدالة

/* ----------------------------------------------------------------------
 *  الزائر الرئيسي: يرجع نوع التعبير (NULL = مجهول أو ما فيش)
 * -------------------------------------------------------------------- */
static Type *visit_children_last(ASTNode *n) {          // زيارة كل الأبناء
    Type *last = NULL;                                  // آخر نوع
    for (size_t i = 0; i < n->child_count; i++) last = visit(n->children[i]);   // كل ابن
    return last;                                        // نوع الأخير
}                                                       // نهاية الدالة

static Type *visit(ASTNode *n) {                        // فحص أي عقدة
    if (!n) return NULL;                                // فارغة
    char a[160], b[160];                                // مخازن

    switch (n->type) {                                  // حسب النوع

    case NODE_PROGRAM: case NODE_DECL_LIST: case NODE_ARG_LIST: case NODE_PARAM_LIST:   // قوائم
        visit_children_last(n);                         // الأبناء
        return NULL;                                    // بدون نوع

    case NODE_BLOCK: case NODE_STMT_LIST: {             // بلوك
        int save = nn_n;                                // حفظ المعلومات
        push_env();                                     // نطاق جديد
        Type *last = NULL;                              // آخر نوع
        for (size_t i = 0; i < n->child_count; i++) last = visit(n->children[i]);   // الجمل
        pop_env();                                      // إغلاقه
        nn_n = save;                                    // استرجاع
        return last;                                    // نوع آخر جملة
    }                                                   // نهاية البلوك
    case NODE_EXPR_STMT:                                // جملة تعبير
        return visit_children_last(n);                  // نوع التعبير

    case NODE_CLASS_DECL: case NODE_INTERFACE_DECL: case NODE_OBJECT_DECL:   // أنواع
        visit_classifier(n);                            // فحصها
        return NULL;                                    // بدون نوع

    case NODE_FUN_DECL:                                 // دالة
        visit_fun(n);                                   // فحصها
        return NULL;                                    // بدون نوع

    case NODE_PARAM:                                    // معامل
        visit_children_last(n);                         // أبناؤه
        return NULL;                                    // بدون نوع

    case NODE_VAR_DECL:                                 // متغير
        visit_var_decl(n);                              // فحصه
        return NULL;                                    // بدون نوع

    case NODE_ASSIGN_STMT:                              // إسناد
        return check_assign(n);                         // فحصه

    case NODE_RETURN_STMT: {                            // return
        Type *t = n->child_count > 0 ? visit(n->children[0]) : T("Unit");   // نوع القيمة
        if (fun_depth == 0) { sem_error(n->line, "'return' is not allowed here (outside of a function)."); return NULL; }   // برا دالة
        if (cur_ret_known && cur_ret) {                 // النوع المطلوب معروف
            if (n->child_count == 0) {                  // بدون قيمة
                if (!is_base_named(cur_ret, "Unit"))    // والدالة ترجع قيمة
                    sem_error(n->line, "'return' without a value in a function that returns '%s'.", ts(cur_ret, a));   // خطأ
            } else if (is_base_named(cur_ret, "Unit")) {   // قيمة في دالة Unit
                sem_error(n->line, "a function with Unit return type cannot return a value.");   // خطأ
            } else if (t && !assignable(cur_ret, n->children[0], t)) {   // نوع غلط
                sem_error(n->line, "type mismatch in return: inferred type is '%s' but '%s' was expected.", ts(t, a), ts(cur_ret, b));   // خطأ
            }                                           // نهاية الشرط
        }                                               // نهاية الشرط
        return T("Nothing");                            // نوع return
    }                                                   // نهاية الحالة

    case NODE_IF_STMT: {                                // if أو when
        if (n->name && !strcmp(n->name, "when")) return check_when(n);   // when
        if (n->child_count == 0) return NULL;           // فارغة
        Type *c = visit(n->children[0]);                // نوع الشرط
        require_bool(c, n->line, "if");                 // لازم منطقي
        int save = nn_n;                                // حفظ المعلومات
        Type *tt = NULL, *et = NULL;                    // نوعي الفرعين
        int has_else = n->child_count > 2;              // فيه else

        extract_facts(n->children[0], 1);               // الشرط صح في then
        if (n->child_count > 1) tt = visit(n->children[1]);   // فحص then
        nn_n = save;                                    // استرجاع
        if (has_else) {                                 // فيه else
            extract_facts(n->children[0], 0);           // الشرط خطأ
            et = visit(n->children[2]);                 // فحص else
            nn_n = save;                                // استرجاع
        } else if (n->child_count > 1 && always_jumps(n->children[1], 1)) {   // then تخرج دائماً
            extract_facts(n->children[0], 0);       /* if (x == null) return  => بعدها x != null */
        }                                               // نهاية الشرط
        if (!has_else) return T("Unit");                // بدون else
        if (n->children[1] && always_jumps(n->children[1], 1)) return et;   // then تقفز
        if (n->children[2] && always_jumps(n->children[2], 1)) return tt;   // else تقفز
        return lub(tt, et);                             // الأب المشترك
    }                                                   // نهاية الحالة

    case NODE_WHILE_STMT: {                             // while
        if (n->child_count < 2) return NULL;            // ناقص
        require_bool(visit(n->children[0]), n->line, "while");   // الشرط
        loop_depth++; visit(n->children[1]); loop_depth--;       // الجسم
        return NULL;                                    // بدون نوع
    }                                                   // نهاية الحالة
    case NODE_DO_WHILE_STMT: {                          // do-while
        if (n->child_count < 2) return NULL;            // ناقص
        loop_depth++; visit(n->children[0]); loop_depth--;       // الجسم
        require_bool(visit(n->children[1]), n->line, "do-while");   // الشرط
        return NULL;                                    // بدون نوع
    }                                                   // نهاية الحالة
    case NODE_FOR_STMT: {                               // for
        Type *it = n->child_count > 0 ? visit(n->children[0]) : NULL;   // المجموعة
        Type *elem = NULL;                              // نوع العنصر
        Type *bt = non_null(it);                        // بدون ?
        if (bt) {                                       // معروف
            if (is_base_named(bt, "IntRange")) elem = T("Int");          // مدى Int
            else if (is_base_named(bt, "LongRange")) elem = T("Long");   // مدى Long
            else if (is_base_named(bt, "CharRange")) elem = T("Char");   // مدى حروف
            else elem = element_type_of(bt);            // مجموعة
        }                                               // نهاية الشرط
        if (is_nullable(it))                            // تقبل null
            sem_error(n->line, "cannot iterate over a nullable value of type '%s'.", ts(it, a));   // خطأ
        Type *declared = parse_type(n->type_name);      // نوع المتغير المكتوب
        if (declared && elem && !subtype(elem, declared))   // ما يتوافقش
            sem_error(n->line, "loop variable type '%s' does not match element type '%s'.", ts(declared, a), ts(elem, b));   // خطأ
        push_env();                                     // نطاق الحلقة
        if (n->name) declare_local(n->name, declared ? declared : elem, SYM_VAL, SEM_HAS_INIT, n->line);   // متغيرها
        loop_depth++;                                   // دخلنا حلقة
        if (n->child_count > 1) visit(n->children[1]);  // الجسم
        loop_depth--;                                   // خرجنا
        pop_env();                                      // إغلاق النطاق
        return NULL;                                    // بدون نوع
    }                                                   // نهاية الحالة
    case NODE_BREAK_STMT: case NODE_CONTINUE_STMT:      // break و continue
        if (loop_depth == 0)                            // برا حلقة
            sem_error(n->line, "'%s' is only allowed inside a loop.", n->type == NODE_BREAK_STMT ? "break" : "continue");   // خطأ
        return T("Nothing");                            // نوعها Nothing

    case NODE_THROW_STMT: {                             // throw
        Type *t = n->child_count > 0 ? visit(n->children[0]) : NULL;   // المرمي
        if (t && !subtype(t, T("Throwable")))           // مش استثناء
            sem_error(n->line, "type mismatch: inferred type is '%s' but 'Throwable' was expected.", ts(t, a));   // خطأ
        return T("Nothing");                            // نوعها Nothing
    }                                                   // نهاية الحالة

    case NODE_TRY_STMT: {                               // try
        Type *res = NULL; int first = 1;                // الناتج
        for (size_t i = 0; i < n->child_count; i++) {   // الأبناء
            Type *t = visit(n->children[i]);            // نوع الابن
            if (n->children[i]->type == NODE_CATCH_CLAUSE || first) {   // try أو catch
                res = first ? t : lub(res, t);          // الأب المشترك
                first = 0;                              // مش الأول
            }                                           // نهاية الشرط
        }                                               // نهاية الحلقة
        return res;                                     // النوع
    }                                                   // نهاية الحالة
    case NODE_CATCH_CLAUSE: {                           // catch
        Type *et = parse_type(n->type_name);            // نوع الاستثناء
        if (et && !subtype(et, T("Throwable")))         // لازم Throwable
            sem_error(n->line, "catch parameter type '%s' must be a subtype of Throwable.", ts(et, a));   // خطأ
        int save = nn_n;                                // حفظ
        push_env();                                     // نطاق
        if (n->name) declare_local(n->name, et, SYM_VAL, SEM_HAS_INIT, n->line);   // متغير الاستثناء
        Type *last = visit_children_last(n);            // الجسم
        pop_env();                                      // إغلاق
        nn_n = save;                                    // استرجاع
        return last;                                    // النوع
    }                                                   // نهاية الحالة

    case NODE_BINARY_EXPR: return check_binary(n);      // تعبير ثنائي

    case NODE_UNARY_EXPR: {                             // تعبير أحادي
        if (n->child_count < 1) return NULL;            // ناقص
        const char *op = n->name ? n->name : "";        // العملية
        Type *t = visit(n->children[0]);                // نوع الطرف

        if (!strcmp(op, "!")) { require_bool(t, n->line, "!"); return T("Boolean"); }   // النفي
        if (!strcmp(op, "!!")) {                        // تأكيد مش null
            if (t && !is_nullable(t) && !is_nothing(t)) // ما لهاش داعي
                sem_warn(n->line, "unnecessary non-null assertion (!!) on a non-null type '%s'.", ts(t, a));   // تحذير
            return non_null(t);                         // بدون ?
        }                                               // نهاية الشرط
        if (!strcmp(op, "-") || !strcmp(op, "+")) {     // إشارة
            if (t && is_prim(non_null(t)) && !is_numeric_type(t))   // مش عدد
                sem_error(n->line, "unary '%s' cannot be applied to '%s'.", op, ts(t, a));   // خطأ
            else if (t && is_nullable(t) && is_numeric_type(t))     // عدد nullable
                sem_error(n->line, "unary '%s' cannot be applied to nullable type '%s'.", op, ts(t, a));   // خطأ
            return t;                                   // نفس النوع
        }                                               // نهاية الشرط
        if (!strncmp(op, "++", 2) || !strncmp(op, "--", 2)) {   // زيادة أو نقص
            check_assignable_target(n->children[0], n->line, NULL);   // لازم متغير
            if (t && !is_numeric_type(t) && is_prim(non_null(t)))     // مش عدد
                sem_error(n->line, "'%.2s' cannot be applied to '%s'.", op, ts(t, a));   // خطأ
            return t;                                   // نفس النوع
        }                                               // نهاية الشرط
        return NULL;                                    // مجهول
    }                                                   // نهاية الحالة

    case NODE_CALL_EXPR:   return check_call(n);        // استدعاء
    case NODE_MEMBER_EXPR: return check_member(n);      // عضو
    case NODE_INDEX_EXPR:  return check_index(n);       // فهرسة

    case NODE_IDENT_EXPR: {                             // اسم
        if (!n->name) return NULL;                      // بدون اسم
        if (!strcmp(n->name, "this")) return cur_class ? T(cur_class) : NULL;   // this
        Symbol *s = find_symbol(n->name);               // البحث
        if (!s) return NULL;                    /* مش معرف: symbol_table.c يبلغ عنه */
        if (s->kind == SYM_OBJECT) return T(s->name);   // أوبجكت
        if (s->kind != SYM_VAL && s->kind != SYM_VAR && s->kind != SYM_PARAM) return NULL;   // مش متغير
        if (is_nullable(s->type) && is_nonnull(n->name)) return s->type->inner;   /* smart cast */
        return s->type;                                 // نوعه
    }                                                   // نهاية الحالة

    case NODE_INT_LITERAL:                              // رقم صحيح
        if (n->type_name) return T(n->type_name);                 /* 5L */
        return (n->int_val > 2147483647LL || n->int_val < -2147483648LL) ? T("Long") : T("Int");   // حسب الحجم
    case NODE_FLOAT_LITERAL:  return T(n->type_name ? n->type_name : "Double");   /* 1.5f */
    case NODE_STRING_LITERAL: return T(n->type_name ? n->type_name : "String");   /* 'c' نوعه Char */
    case NODE_BOOL_LITERAL:   return T("Boolean");                  // منطقي
    case NODE_NULL_LITERAL:   return create_nullable_type(T("Nothing"));   // null

    default:                                            // أي عقدة ثانية
        return visit_children_last(n);                  // أبناؤها
    }                                                   // نهاية switch
}                                                       // نهاية visit

/* ----------------------------------------------------------------------
 *  مسح أولي: معلومات نحتاجوها قبل زيارة الأجسام
 *   - أي val عام أو عضو عنده قيمة أولية (لفحص إعادة الإسناد)
 *   - أي دوال عندها معاملات افتراضية (لفحص العدد)
 * -------------------------------------------------------------------- */
static int body_declares(ASTNode *n, const char *name) {   // هل الجسم يعرف الاسم
    for (size_t i = 0; n && i < n->child_count; i++) {     // الأبناء
        ASTNode *c = n->children[i];                       // الابن
        if (c->type == NODE_VAR_DECL && c->name && !strcmp(c->name, name)) return 1;   // تعريفه
        if (c->type == NODE_DECL_LIST && body_declares(c, name)) return 1;             // بحث داخلي
    }                                                      // نهاية الحلقة
    return 0;                                              // لا
}                                                          // نهاية الدالة

static void prescan(ASTNode *n, Scope *sc) {               // المسح الأولي
    if (!n || !sc) return;                                 // ما فيش شي
    for (size_t i = 0; i < n->child_count; i++) {          // الأبناء
        ASTNode *c = n->children[i];                       // الابن
        switch (c->type) {                                 // حسب نوعه
        case NODE_VAR_DECL:                                // متغير
            if (c->name && c->child_count > 0) {           // له قيمة
                Symbol *s = scope_find(sc, c->name, 0);    // رمزه
                if (s) s->flags |= SEM_HAS_INIT;           // نعلموه
            }                                              // نهاية الشرط
            break;                                         // خروج
        case NODE_FUN_DECL: {                              // دالة
            ASTNode *ps[64]; int np = collect_params(c, ps, 64), defaults = 0;   // معاملاتها
            for (int k = 0; k < np; k++) if (ps[k]->int_val) defaults = 1;       // فيه افتراضي
            if (defaults && c->name)                       // لو نعم
                for (Symbol *s = sc->head; s; s = s->next) {   // ندوروا رمزها
                    int va;                                // vararg
                    if (s->kind == SYM_FUNCTION && !strcmp(s->name, c->name) && param_count(s, &va) == np)   // نفس الدالة
                        s->flags |= SEM_DEFAULTS;          // نعلموها
                }                                          // نهاية الحلقة
            break;                                         // خروج
        }                                                  // نهاية الحالة
        case NODE_CLASS_DECL: case NODE_INTERFACE_DECL: case NODE_OBJECT_DECL: {   // أنواع
            Scope *cs = find_class_scope(c->name);         // نطاقها
            if (cs) {                                      // موجود
                /* val/var ما عرفهاش حتى تعريف في الجسم
                   معناها جاية من الباني، فهي مهيأة */
                for (Symbol *m = cs->head; m; m = m->next)   // الأعضاء
                    if ((m->kind == SYM_VAL || m->kind == SYM_VAR) && !body_declares(c, m->name))   // من الباني
                        m->flags |= SEM_HAS_INIT;          // مهيأة
                prescan(c, cs);                            // مسح داخلي
            }                                              // نهاية الشرط
            break;                                         // خروج
        }                                                  // نهاية الحالة
        case NODE_DECL_LIST: case NODE_BLOCK: case NODE_STMT_LIST: case NODE_PROGRAM:   // قوائم
            prescan(c, sc);                                // مسح داخلي
            break;                                         // خروج
        default: break;                                    // الباقي نتجاهلوه
        }                                                  // نهاية switch
    }                                                      // نهاية الحلقة
}                                                          // نهاية الدالة

/* ----------------------------------------------------------------------
 *  نقطة الدخول
 * -------------------------------------------------------------------- */
void check_semantics(ASTNode *root) {                      // تشغيل التحليل الدلالي
    if (!root) return;                                     // ما فيش شجرة
    Scope *sc = current_scope();                           // النطاق الحالي
    while (sc && sc->kind != SCOPE_GLOBAL && sc->parent) sc = sc->parent;   // نطلعوا للعام
    gscope = sc;                                           // حفظه

    env = NULL; cur_class = NULL; cur_ret = NULL; cur_ret_known = 0;   // تصفير الحالة
    fun_depth = 0; loop_depth = 0; nn_n = 0;               // تصفير العدادات

    prescan(root, gscope);                                 // المسح الأولي
    visit(root);                                           // الفحص الكامل
}                                                          // نهاية الدالة

/* ----------------------------------------------------------------------
 *  الأحجام والإزاحات (يستعملها كود IR القديم)
 * -------------------------------------------------------------------- */
int get_type_size(const Type *t) {                         // حجم النوع بالبايت
    if (!t) return 8;                                      // مجهول
    if (t->kind == TYPE_NULLABLE || t->kind == TYPE_FUNCTION) return 8;   // مؤشر
    if (is_base_named(t, "Byte") || is_base_named(t, "Boolean")) return 1;   // بايت
    if (is_base_named(t, "Short") || is_base_named(t, "Char")) return 2;     // اثنين
    if (is_base_named(t, "Int") || is_base_named(t, "Float")) return 4;      // أربعة
    return 8;                                              // الباقي
}                                                          // نهاية الدالة

/* إزاحة خاصية داخل كلاسها = مجموع أحجام اللي قبلها */
int get_member_offset(const Type *owner_type, const char *member_name) {
    if (!owner_type || !member_name) return -1;            // ناقص
    if (owner_type->kind == TYPE_NULLABLE) owner_type = owner_type->inner;   // بدون ?
    if (!owner_type || owner_type->kind != TYPE_BASE) return -1;   // مش كلاس
    Scope *cs = find_class_scope(owner_type->name);        // نطاقه
    if (!cs) return -1;                                    // مش موجود
    int off = 0;                                           // الإزاحة
    for (Symbol *s = cs->head; s; s = s->next) {           // الأعضاء
        if (s->kind != SYM_VAL && s->kind != SYM_VAR) continue;   // الخصائص بس
        if (strcmp(s->name, member_name) == 0) return off; // لقيناها
        off += get_type_size(s->type);                     // نزيدوا حجمها
    }                                                      // نهاية الحلقة
    return -1;                                             // مش موجودة
}                                                          // نهاية الدالة