
#include <stdio.h>    // الطباعة والملفات
#include <stdlib.h>   // إدارة الذاكرة و exit
#include <string.h>   // دوال النصوص
 
#include "ir_generator.h"   // تعريفات الـ IR
 
/* ---------------------------------------------------------------------
 *  IR lists (head + tail)
 * ------------------------------------------------------------------- */
typedef struct { Instruction *head, *tail; } IRList;   // قائمة مترابطة: أول وآخر تعليمة
 
static IRList global_list = { NULL, NULL };   // تعليمات المستوى العام
static IRList main_list   = { NULL, NULL };   // تعليمات دالة main
static IRList other_list  = { NULL, NULL };   // تعليمات باقي الدوال
 
Instruction *global_declarations_head = NULL;   // مؤشر عام لبداية القائمة العامة
Instruction *main_ir_head = NULL;               // مؤشر عام لبداية main
Instruction *other_funcs_ir_head = NULL;        // مؤشر عام لبداية باقي الدوال
 
static IRList *current_list = &global_list;   // القائمة اللي نكتبوا فيها توا
static int is_in_main_function = 0;           // هل نحن داخل main
 
/* class context (methods get the receiver as ARG0) and the names that are
   local to the function being generated (to tell a field from a local) */
static Scope *cur_class_cs = NULL;   // نطاق الكلاس الحالي
static int    method_ctx = 0;        // هل الدالة الحالية ميثود في كلاس
static int    fun_depth_ir = 0;      // عمق تداخل الدوال
static const char *locals[512];      // أسماء المتغيرات المحلية
static int    nlocals = 0;           // عددها
 
static void add_local(const char *n) { if (n && nlocals < 512) locals[nlocals++] = n; }   // إضافة اسم محلي
static int  is_local(const char *n) {                                  // هل الاسم محلي؟
    for (int i = 0; i < nlocals; i++) if (strcmp(locals[i], n) == 0) return 1;   // لو لقيناه نرجعوا 1
    return 0;                                                          // غير محلي
}                                                                      // نهاية الدالة
 
static int temp_counter  = 0;   // عداد المتغيرات المؤقتة t0, t1
static int label_counter = 0;   // عداد العناوين L0, L1
 
/* ---------------------------------------------------------------------
 *  String pool: كل النصوص تتحرر مرة وحدة => لا double free
 * ------------------------------------------------------------------- */
static char **str_pool = NULL;                 // مصفوفة مؤشرات لكل النصوص
static size_t pool_count = 0, pool_cap = 0;    // عدد النصوص والسعة
 
static char *ir_strdup(const char *s) {        // ينسخ نص ويسجله في المخزن
    if (!s) s = "";                            // NULL يصبح نص فاضي
    size_t len = strlen(s) + 1;                // الطول مع رمز النهاية
    char *copy = (char *)malloc(len);          // حجز ذاكرة
    if (!copy) { fprintf(stderr, "Out of memory (IR string).\n"); exit(1); }   // فشل الحجز
    memcpy(copy, s, len);                      // نسخ النص
 
    if (pool_count == pool_cap) {              // لو المخزن امتلا
        pool_cap = pool_cap ? pool_cap * 2 : 128;   // السعة 128 أو الضعف
        char **np = (char **)realloc(str_pool, pool_cap * sizeof(char *));   // تكبير المخزن
        if (!np) { fprintf(stderr, "Out of memory (IR pool).\n"); exit(1); }   // فشل التكبير
        str_pool = np;                         // اعتماد المخزن الجديد
    }                                          // نهاية الشرط
    str_pool[pool_count++] = copy;             // تسجيل النسخة
    return copy;                               // إرجاعها
}                                              // نهاية الدالة
 
static void free_string_pool(void) {                            // تحرير كل النصوص
    for (size_t i = 0; i < pool_count; i++) free(str_pool[i]);  // تحرير كل نص
    free(str_pool);                                             // تحرير المصفوفة
    str_pool = NULL;                                            // تصفير المؤشر
    pool_count = pool_cap = 0;                                  // تصفير العدادات
}                                                               // نهاية الدالة
 
/* ---------------------------------------------------------------------
 *  Operand constructors
 * ------------------------------------------------------------------- */
static Operand op_none(void)  { Operand o; o.type = OP_NONE; o.val.int_val = 0; return o; }            // معامل فاضي
static Operand op_null(void)  { Operand o; o.type = OP_NULL_CONST; o.val.int_val = 0; return o; }      // ثابت null
static Operand op_int(long long v)  { Operand o; o.type = OP_INT_CONST; o.val.int_val = v; return o; }      // ثابت صحيح
static Operand op_float(double v)   { Operand o; o.type = OP_FLOAT_CONST; o.val.float_val = v; return o; }  // ثابت عشري
static Operand op_bool(int v)       { Operand o; o.type = OP_BOOL_CONST; o.val.int_val = v ? 1 : 0; return o; }   // ثابت منطقي
static Operand op_string(const char *s) { Operand o; o.type = OP_STRING_LITERAL; o.val.name = ir_strdup(s); return o; }   // ثابت نصي
static Operand op_ident(const char *s)  { Operand o; o.type = OP_IDENTIFIER; o.val.name = ir_strdup(s); return o; }       // اسم متغير
static Operand op_type(const char *s)   { Operand o; o.type = OP_TYPE; o.val.name = ir_strdup(s); return o; }             // اسم نوع
 
static Operand op_temp(void) {                               // متغير مؤقت جديد
    char buf[32];                                            // مخزن للاسم
    snprintf(buf, sizeof buf, "t%d", temp_counter++);        // تكوين الاسم
    Operand o; o.type = OP_TEMPORARY; o.val.name = ir_strdup(buf);   // إعداد المعامل
    return o;                                                // إرجاعه
}                                                            // نهاية الدالة
 
static Operand op_label(void) {                              // عنوان قفز جديد
    char buf[32];                                            // مخزن للاسم
    snprintf(buf, sizeof buf, "L%d", label_counter++);       // تكوين الاسم
    Operand o; o.type = OP_LABEL; o.val.name = ir_strdup(buf);   // إعداد المعامل
    return o;                                                // إرجاعه
}                                                            // نهاية الدالة
 
static Operand op_label_named(const char *s) {               // عنوان باسم محدد
    Operand o; o.type = OP_LABEL; o.val.name = ir_strdup(s); // إعداد المعامل
    return o;                                                // إرجاعه
}                                                            // نهاية الدالة
 
/* ---------------------------------------------------------------------
 *  Emit
 * ------------------------------------------------------------------- */
static void emit(OpCode opcode, Operand result, Operand arg1, Operand arg2) {   // إضافة تعليمة للقائمة الحالية
    Instruction *instr = (Instruction *)malloc(sizeof(Instruction));            // حجز تعليمة
    if (!instr) { fprintf(stderr, "Out of memory for IR instruction.\n"); exit(1); }   // فشل الحجز
    instr->opcode = opcode;    // نوع العملية
    instr->result = result;    // الناتج
    instr->arg1 = arg1;        // المعامل الأول
    instr->arg2 = arg2;        // المعامل الثاني
    instr->next = NULL;        // ما بعدها شي
 
    if (!current_list->head) current_list->head = current_list->tail = instr;   // أول تعليمة
    else { current_list->tail->next = instr; current_list->tail = instr; }      // أو نضيفوها في الآخر
 
    /* حدّثي الـ heads العامة */
    global_declarations_head = global_list.head;   // تحديث رأس العام
    main_ir_head             = main_list.head;     // تحديث رأس main
    other_funcs_ir_head      = other_list.head;    // تحديث رأس الدوال
}                                                  // نهاية emit
 
static void emit_label(Operand l) { emit(IR_LABEL, l, op_none(), op_none()); }   // تعليمة عنوان
static void emit_goto(Operand l)  { emit(IR_GOTO, l, op_none(), op_none()); }    // قفز غير مشروط
static void emit_assign(Operand dst, Operand src) { emit(IR_ASSIGN, dst, src, op_none()); }   // إسناد
 
/* ---------------------------------------------------------------------
 *  Loop label stacks (يدعم nested loops)
 * ------------------------------------------------------------------- */
#define MAX_LOOP_DEPTH 256                       // أقصى تداخل للحلقات
static Operand break_stack[MAX_LOOP_DEPTH];      // مكدس عناوين break
static Operand continue_stack[MAX_LOOP_DEPTH];   // مكدس عناوين continue
static int loop_depth = 0;                       // عمق الحلقة الحالي
 
static void push_loop(Operand brk, Operand cont) {   // دخول حلقة
    if (loop_depth >= MAX_LOOP_DEPTH) { fprintf(stderr, "Loop nesting too deep.\n"); exit(1); }   // تجاوز الحد
    break_stack[loop_depth] = brk;                   // حفظ عنوان الخروج
    continue_stack[loop_depth] = cont;               // حفظ عنوان المتابعة
    loop_depth++;                                    // زيادة العمق
}                                                    // نهاية الدالة
static void pop_loop(void) { if (loop_depth > 0) loop_depth--; }   // خروج من حلقة
 
/* ---------------------------------------------------------------------
 *  Printing
 * ------------------------------------------------------------------- */
static void print_operand(FILE *fp, Operand op) {   // طباعة معامل
    switch (op.type) {                              // حسب نوعه
        case OP_NONE: break;                        // لا شي
        case OP_INT_CONST:      fprintf(fp, "%lld", op.val.int_val); break;      // رقم صحيح
        case OP_FLOAT_CONST:    fprintf(fp, "%g", op.val.float_val); break;      // رقم عشري
        case OP_STRING_LITERAL: {                               // نص
            const char *t = op.val.name ? op.val.name : "";     // محتوى النص
            if (t[0] == '"') fprintf(fp, "%s", t);              // فيه تنصيص من قبل
            else fprintf(fp, "\"%s\"", t);                      // نزيد التنصيص
            break;                                              // خروج
        }                                                       // نهاية الحالة
        case OP_BOOL_CONST: fprintf(fp, "%d", op.val.int_val ? 1 : 0); break;    // منطقي
        case OP_NULL_CONST:     fprintf(fp, "0"); break;     /* the interpreter has no null: use 0 */
        case OP_IDENTIFIER:                                  // متغير
        case OP_TEMPORARY:                                   // مؤقت
        case OP_LABEL:                                       // عنوان
        case OP_TYPE:           fprintf(fp, "%s", op.val.name ? op.val.name : "?"); break;   // نطبعوا الاسم
    }                                                        // نهاية switch
}                                                            // نهاية الدالة
 
static const char *opcode_name(OpCode c) {                   // اسم العملية كنص
    switch (c) {                                             // حسب العملية
        case IR_ADD: return "ADD";       case IR_SUB: return "SUB";        // جمع وطرح
        case IR_MUL: return "MUL";       case IR_DIV: return "DIV";        // ضرب وقسمة
        case IR_MOD: return "MOD";       case IR_EQ:  return "EQ";         // باقي ومساواة
        case IR_NE:  return "NE";        case IR_LT:  return "LT";         // لا يساوي وأصغر
        case IR_GT:  return "GT";        case IR_LE:  return "LE";         // أكبر وأصغر أو يساوي
        case IR_GE:  return "GE";        case IR_RANGE: return "RANGE";    // أكبر أو يساوي ومدى
        case IR_IN:  return "IN";        case IR_NOT_IN: return "NOT_IN";  // in و !in
        case IR_IS:  return "IS";        case IR_NOT_IS: return "NOT_IS";  // is و !is
        case IR_AS:  return "AS";        case IR_AS_SAFE: return "AS_SAFE";   // as و as?
        case IR_NOT_NULL: return "NOT_NULL";           // !!
        case IR_UNARY_MINUS: return "UMINUS";          // سالب
        case IR_UNARY_PLUS:  return "UPLUS";           // موجب
        case IR_NOT: return "NOT";                     // نفي
        case IR_ASSIGN: return "ASSIGN";               // إسناد
        case IR_ALLOC_OBJ: return "ALLOC_HEAP";        // حجز في الـ heap
        case IR_MEMBER_LOAD: return "MEMBER_LOAD";     // قراءة عضو
        case IR_MEMBER_STORE: return "MEMBER_STORE";   // كتابة عضو
        case IR_INDEX_LOAD: return "INDEX_LOAD";       // قراءة بالفهرس
        case IR_INDEX_STORE: return "INDEX_STORE";     // كتابة بالفهرس
        default: return "???";                         // غير معروف
    }                                                  // نهاية switch
}                                                      // نهاية الدالة
 
static void print_label_name(FILE *fp, Operand l) {                      // طباعة اسم عنوان
    if (l.type == OP_LABEL && l.val.name) fprintf(fp, "%s", l.val.name); // لو صحيح نطبعوه
    else fprintf(fp, "<invalid-label>");                                 // وإلا رسالة
}                                                                        // نهاية الدالة
 
static void print_ir_list(FILE *fp, Instruction *head) {   // طباعة قائمة تعليمات
    for (Instruction *c = head; c; c = c->next) {          // نمروا على كل تعليمة
        switch (c->opcode) {                               // حسب العملية
            case IR_HALT:  fprintf(fp, "\tHALT\n"); break; // إيقاف
            case IR_NOP:   fprintf(fp, "\tNOP\n"); break;  // لا عملية
            case IR_LABEL:                                 // عنوان
                print_label_name(fp, c->result);           // اسمه
                fprintf(fp, ":\n");                        // ثم نقطتين
                break;                                     // خروج
            case IR_GOTO:                                  // قفز
                fprintf(fp, "\tJUMP ");                    // اسم التعليمة
                print_label_name(fp, c->result);           // الوجهة
                fprintf(fp, "\n");                         // سطر جديد
                break;                                     // خروج
            case IR_IF_FALSE_GOTO:                         // قفز لو خطأ
            case IR_IF_TRUE_GOTO:                          // قفز لو صح
                fprintf(fp, "\t%s ", c->opcode == IR_IF_FALSE_GOTO ? "JUMPF" : "JUMPT");   // اختيار الاسم
                print_label_name(fp, c->result);           // الوجهة
                fprintf(fp, ", ");                         // فاصلة
                print_operand(fp, c->arg1);                // الشرط
                fprintf(fp, "\n");                         // سطر جديد
                break;                                     // خروج
            case IR_CALL:                                  // استدعاء
                fprintf(fp, "\tCALL ");                    // اسم التعليمة
                print_operand(fp, c->arg1);                // اسم الدالة
                fprintf(fp, ", %lld, ", c->arg2.val.int_val);   // عدد المعاملات
                print_operand(fp, c->result);              // مكان الناتج
                fprintf(fp, "\n");                         // سطر جديد
                break;                                     // خروج
            case IR_PARAM:                                 // تمرير معامل
                fprintf(fp, "\tPARAM ");                   // اسم التعليمة
                print_operand(fp, c->arg1);                // القيمة
                fprintf(fp, "\n");                         // سطر جديد
                break;                                     // خروج
            case IR_PRINT:                                 // طباعة
                fprintf(fp, "\tPRINT ");                   // اسم التعليمة
                print_operand(fp, c->arg1);                // القيمة
                fprintf(fp, "\n");                         // سطر جديد
                break;                                     // خروج
            case IR_THROW:                                 // رمي استثناء
                fprintf(fp, "\tTHROW ");                   // اسم التعليمة
                print_operand(fp, c->arg1);                // القيمة
                fprintf(fp, "\n");                         // سطر جديد
                break;                                     // خروج
            case IR_RETURN:                                // رجوع
                fprintf(fp, "\tRETURN");                   // اسم التعليمة
                if (c->arg1.type != OP_NONE) { fprintf(fp, " "); print_operand(fp, c->arg1); }   // القيمة لو موجودة
                fprintf(fp, "\n");                         // سطر جديد
                break;                                     // خروج
            /* two-operand forms: result, arg1 */
            case IR_ASSIGN: case IR_UNARY_MINUS: case IR_UNARY_PLUS:   // تعليمات بمعاملين
            case IR_NOT: case IR_NOT_NULL: case IR_ALLOC_OBJ:          // وهذي زيهم
                fprintf(fp, "\t%s ", opcode_name(c->opcode));          // اسم العملية
                print_operand(fp, c->result);                          // الناتج
                fprintf(fp, ", ");                                     // فاصلة
                print_operand(fp, c->arg1);                            // المعامل
                fprintf(fp, "\n");                                     // سطر جديد
                break;                                                 // خروج
            /* three-operand forms */
            default:                                       // تعليمات بثلاثة معاملات
                fprintf(fp, "\t%s ", opcode_name(c->opcode));   // اسم العملية
                print_operand(fp, c->result);              // الناتج
                fprintf(fp, ", ");                         // فاصلة
                print_operand(fp, c->arg1);                // الأول
                fprintf(fp, ", ");                         // فاصلة
                print_operand(fp, c->arg2);                // الثاني
                fprintf(fp, "\n");                         // سطر جديد
                break;                                     // خروج
        }                                                  // نهاية switch
    }                                                      // نهاية الحلقة
}                                                          // نهاية الدالة
 
void print_ir_to_file(const char *filename) {   // حفظ الـ IR في ملف
    FILE *fp = fopen(filename, "w");            // فتح للكتابة
    if (!fp) { perror("Could not open 3AC output file"); return; }   // فشل الفتح
    fprintf(fp, "# --- GLOBAL DECLARATIONS ---\n");   // عنوان القسم العام
    print_ir_list(fp, global_list.head);              // طباعته
    fprintf(fp, "\n# --- MAIN FUNCTION ---\n");       // عنوان main
    if (!main_list.head) fprintf(fp, "# (no 'fun main' in this file)\n");   // لو ما فيش main
    print_ir_list(fp, main_list.head);                // طباعة main
    fprintf(fp, "\n# --- OTHER FUNCTIONS ---\n");     // عنوان باقي الدوال
    print_ir_list(fp, other_list.head);               // طباعتها
    fclose(fp);                                       // إغلاق الملف
}                                                     // نهاية الدالة
 
void print_ir_to_stdout(void) {                       // طباعة الـ IR على الشاشة
    printf("\n================ 3-Address Code (IR) ================\n");   // العنوان الرئيسي
    printf("# --- GLOBAL DECLARATIONS ---\n");        // القسم العام
    print_ir_list(stdout, global_list.head);          // طباعته
    printf("\n# --- MAIN FUNCTION ---\n");            // قسم main
    if (!main_list.head) printf("# (no 'fun main' in this file)\n");   // لو ما فيش main
    print_ir_list(stdout, main_list.head);            // طباعة main
    printf("\n# --- OTHER FUNCTIONS ---\n");          // باقي الدوال
    print_ir_list(stdout, other_list.head);           // طباعتها
}                                                     // نهاية الدالة
 
/* ---------------------------------------------------------------------
 *  Cleanup (instructions فقط؛ النصوص تتحرر من الـ pool)
 * ------------------------------------------------------------------- */
static void free_instr_list(Instruction *head) {   // تحرير قائمة تعليمات
    while (head) {                                 // طالما فيه تعليمات
        Instruction *t = head;                     // نمسكوا الحالية
        head = head->next;                         // ننتقلوا للي بعدها
        free(t);                                   // نحرروها
    }                                              // نهاية الحلقة
}                                                  // نهاية الدالة
 
void free_ir_lists(void) {                     // تنظيف كل شي
    free_instr_list(global_list.head);         // تحرير العامة
    free_instr_list(main_list.head);           // تحرير main
    free_instr_list(other_list.head);          // تحرير الباقي
    global_list.head = global_list.tail = NULL;   // تصفير العامة
    main_list.head   = main_list.tail   = NULL;   // تصفير main
    other_list.head  = other_list.tail  = NULL;   // تصفير الباقي
    global_declarations_head = main_ir_head = other_funcs_ir_head = NULL;   // تصفير الرؤوس
    free_string_pool();                        // تحرير النصوص
    temp_counter = label_counter = 0;          // تصفير العدادات
    loop_depth = 0;                            // تصفير عمق الحلقات
    current_list = &global_list;               // الرجوع للقائمة العامة
    is_in_main_function = 0;                   // خارج main
    cur_class_cs = NULL; method_ctx = 0; fun_depth_ir = 0; nlocals = 0;   // تصفير سياق الكلاس
}                                              // نهاية الدالة
 
/* ---------------------------------------------------------------------
 *  Peephole optimizer (آمن):
 *   - ASSIGN x, x           -> حذف
 *   - NOP                   -> حذف
 *   - JUMP L ; L:           -> حذف الـ JUMP
 * ------------------------------------------------------------------- */
static int operands_equal(Operand a, Operand b) {   // هل المعاملين متساويين
    if (a.type != b.type) return 0;                 // النوع مختلف
    switch (a.type) {                               // حسب النوع
        case OP_INT_CONST: case OP_BOOL_CONST: return a.val.int_val == b.val.int_val;   // مقارنة أعداد
        case OP_FLOAT_CONST: return a.val.float_val == b.val.float_val;                 // مقارنة عشرية
        case OP_IDENTIFIER: case OP_TEMPORARY: case OP_LABEL: case OP_TYPE:             // أنواع لها اسم
            return strcmp(a.val.name, b.val.name) == 0;                                 // مقارنة الأسماء
        case OP_NONE: case OP_NULL_CONST: return 1;     // دائما متساويين
        default: return 0;                              // غير ذلك لا
    }                                                   // نهاية switch
}                                                       // نهاية الدالة
 
Instruction *optimize_ir(Instruction *head) {   // تحسين القائمة
    Instruction *prev = NULL, *cur = head;      // السابقة والحالية
    while (cur) {                               // نمروا على الكل
        int remove = 0;                         // هل نحذفوها
        if (cur->opcode == IR_NOP) remove = 1;  // NOP تنحذف
        else if (cur->opcode == IR_ASSIGN && operands_equal(cur->result, cur->arg1)) remove = 1;   // x = x تنحذف
        else if (cur->opcode == IR_GOTO && cur->next && cur->next->opcode == IR_LABEL &&   // قفز للسطر
                 operands_equal(cur->result, cur->next->result)) remove = 1;               // اللي بعده مباشرة
 
        if (remove) {                            // لو بنحذفوا
            Instruction *dead = cur;             // نمسكوها
            cur = cur->next;                     // ننتقلوا للتالية
            if (prev) prev->next = cur; else head = cur;   // نربطوا القائمة من جديد
            free(dead);                          // تحرير المحذوفة
        } else {                                 // وإلا
            prev = cur;                          // تصبح سابقة
            cur = cur->next;                     // ننتقلوا للتالية
        }                                        // نهاية الشرط
    }                                            // نهاية الحلقة
    return head;                                 // الرأس الجديد
}                                                // نهاية الدالة
 
/* يطبق الـ optimizer ويعيد ضبط الـ tails */
static void optimize_list(IRList *l) {                       // تحسين قائمة
    l->head = optimize_ir(l->head);                          // تطبيق التحسين
    l->tail = l->head;                                       // نبدوا من الرأس
    while (l->tail && l->tail->next) l->tail = l->tail->next;   // نوصلوا للذيل
}                                                            // نهاية الدالة
 
void optimize_all_ir(void) {                       // تحسين القوائم الثلاث
    optimize_list(&global_list);                   // العامة
    optimize_list(&main_list);                     // main
    optimize_list(&other_list);                    // الباقي
    global_declarations_head = global_list.head;   // تحديث الرأس
    main_ir_head             = main_list.head;     // تحديث الرأس
    other_funcs_ir_head      = other_list.head;    // تحديث الرأس
}                                                  // نهاية الدالة
 
/* ---------------------------------------------------------------------
 *  Helpers لتوليد الـ IR
 * ------------------------------------------------------------------- */
static OpCode compound_opcode(const char *name) {   // عملية الإسناد المركب
    if (!name) return IR_NOP;                       // ما فيش اسم
    if (strcmp(name, "+=") == 0) return IR_ADD;     // +=
    if (strcmp(name, "-=") == 0) return IR_SUB;     // -=
    if (strcmp(name, "*=") == 0) return IR_MUL;     // *=
    if (strcmp(name, "/=") == 0) return IR_DIV;     // /=
    if (strcmp(name, "%=") == 0) return IR_MOD;     // %=
    return IR_NOP;  /* "=" */
}                                                   // نهاية الدالة
 
static OpCode binary_opcode(const char *op) {   // تحويل رمز العملية إلى opcode
    if (!op) return IR_NOP;                     // ما فيش رمز
    if (!strcmp(op, "+"))   return IR_ADD;      // جمع
    if (!strcmp(op, "-"))   return IR_SUB;      // طرح
    if (!strcmp(op, "*"))   return IR_MUL;      // ضرب
    if (!strcmp(op, "/"))   return IR_DIV;      // قسمة
    if (!strcmp(op, "%"))   return IR_MOD;      // باقي القسمة
    if (!strcmp(op, "=="))  return IR_EQ;       // يساوي
    if (!strcmp(op, "!="))  return IR_NE;       // لا يساوي
    if (!strcmp(op, "<"))   return IR_LT;       // أصغر
    if (!strcmp(op, ">"))   return IR_GT;       // أكبر
    if (!strcmp(op, "<="))  return IR_LE;       // أصغر أو يساوي
    if (!strcmp(op, ">="))  return IR_GE;       // أكبر أو يساوي
    if (!strcmp(op, ".."))  return IR_RANGE;    // مدى
    if (!strcmp(op, "in"))  return IR_IN;       // داخل
    if (!strcmp(op, "!in")) return IR_NOT_IN;   // مش داخل
    if (!strcmp(op, "is"))  return IR_IS;       // من نوع
    if (!strcmp(op, "!is")) return IR_NOT_IS;   // مش من نوع
    if (!strcmp(op, "as"))  return IR_AS;       // تحويل
    if (!strcmp(op, "as?")) return IR_AS_SAFE;  // تحويل آمن
    return IR_NOP;                              // غير معروف
}                                               // نهاية الدالة
 
static int is_type_op(OpCode c) {                                          // هل العملية على نوع
    return c == IR_IS || c == IR_NOT_IS || c == IR_AS || c == IR_AS_SAFE;  // is أو as
}                                                                          // نهاية الدالة
 
/* x && y  /  x || y  (lazy, حسب الـ spec) */
static Operand gen_short_circuit(ASTNode *node, int is_and) {   // توليد && و ||
    Operand res = op_temp();                     // مكان النتيجة
    Operand end = op_label();                    // عنوان النهاية
 
    Operand lhs = Generate_IR(node->children[0]);   // حساب الأيسر
    emit_assign(res, lhs);                          // النتيجة = الأيسر
    emit(is_and ? IR_IF_FALSE_GOTO : IR_IF_TRUE_GOTO, end, res, op_none());   // لو الأيسر يكفي نقفزوا
 
    Operand rhs = Generate_IR(node->children[1]);   // حساب الأيمن
    emit_assign(res, rhs);                          // النتيجة = الأيمن
    emit_label(end);                                // النهاية
    return res;                                     // إرجاع النتيجة
}                                                   // نهاية الدالة
 
/* x ?: y  (الطرف الأيمن يتقيّم بس لو الأيسر null) */
static Operand gen_elvis(ASTNode *node) {       // توليد ?:
    Operand res = op_temp();                    // مكان النتيجة
    Operand end = op_label();                   // عنوان النهاية
 
    Operand lhs = Generate_IR(node->children[0]);   // حساب الأيسر
    emit_assign(res, lhs);                          // حفظه
 
    Operand is_null = op_temp();                        // مؤقت للفحص
    emit(IR_EQ, is_null, res, op_null());               // هل هو null
    emit(IR_IF_FALSE_GOTO, end, is_null, op_none());    // لو لا نخلوه
 
    Operand rhs = Generate_IR(node->children[1]);   // حساب البديل
    emit_assign(res, rhs);                          // حفظه
    emit_label(end);                                // النهاية
    return res;                                     // إرجاع النتيجة
}                                                   // نهاية الدالة
 
static void gen_for_range(ASTNode *node, ASTNode *range);   // تصريح مسبق
 
/* for (v in C) body  ==>  it = C.iterator(); while (it.hasNext()) { v = it.next(); body }
   الافتراض: node->name = اسم المتغير، children[0] = الـ iterable، children[1] = الـ body */
static void gen_for(ASTNode *node) {   // توليد حلقة for
    if (node->child_count > 0 && node->children[0]->type == NODE_BINARY_EXPR &&   // لو على تعبير ثنائي
        node->children[0]->name && strcmp(node->children[0]->name, "..") == 0 &&  // وهو مدى ..
        node->children[0]->child_count >= 2) {                                    // وفيه طرفين
        gen_for_range(node, node->children[0]);                                   // نولدوا حلقة عد
        return;                                                                   // ونرجعوا
    }                                                                             // نهاية الشرط
    fprintf(stderr, "IR warning: 'for' over a non-range iterable needs iterator support (not in the 3AC interpreter).\n");   // تحذير
    Operand lbl_cond = op_label();   // عنوان الشرط
    Operand lbl_end  = op_label();   // عنوان النهاية
 
    add_local(node->name);                                        // متغير الحلقة محلي
    Operand var_op = op_ident(node->name ? node->name : "_it");   // معامل المتغير
    Operand iterable = node->child_count > 0 ? Generate_IR(node->children[0]) : op_none();   // المجموعة
 
    Operand iter = op_temp();                           // مكان المكرر
    emit(IR_PARAM, op_none(), iterable, op_none());     // تمرير المجموعة
    emit(IR_CALL, iter, op_ident("iterator"), op_int(1));   // طلب المكرر
 
    push_loop(lbl_end, lbl_cond);   // تسجيل الحلقة
 
    emit_label(lbl_cond);                                       // بداية الفحص
    Operand has_next = op_temp();                               // نتيجة الفحص
    emit(IR_PARAM, op_none(), iter, op_none());                 // تمرير المكرر
    emit(IR_CALL, has_next, op_ident("hasNext"), op_int(1));    // هل فيه عنصر
    emit(IR_IF_FALSE_GOTO, lbl_end, has_next, op_none());       // لو لا نطلعوا
 
    Operand nxt = op_temp();                              // العنصر التالي
    emit(IR_PARAM, op_none(), iter, op_none());           // تمرير المكرر
    emit(IR_CALL, nxt, op_ident("next"), op_int(1));      // جلب العنصر
    emit_assign(var_op, nxt);                             // وضعه في المتغير
 
    if (node->child_count > 1) Generate_IR(node->children[1]);   // جسم الحلقة
 
    emit_goto(lbl_cond);    // رجوع للفحص
    emit_label(lbl_end);    // نهاية الحلقة
 
    pop_loop();             // إزالة الحلقة من المكدس
}                           // نهاية الدالة
 
/* ---- class layout (objects live on the heap: field i = cell i) ---- */
static Scope *global_scope_of(void) {   // إيجاد النطاق العام
    Scope *g = current_scope();         // نبدوا من الحالي
    while (g && g->kind != SCOPE_GLOBAL && g->parent) g = g->parent;   // نطلعوا للأعلى
    return g;                           // إرجاعه
}                                       // نهاية الدالة
 
static int class_field_count(Scope *cs) {   // عدد حقول الكلاس
    int n = 0;                              // العداد
    for (Symbol *s = cs->head; s; s = s->next)                 // كل الرموز
        if (s->kind == SYM_VAL || s->kind == SYM_VAR) n++;     // نعدوا الخصائص بس
    return n;                               // العدد
}                                           // نهاية الدالة
 
static int find_field_in(Scope *sc, const char *name) {          // بحث عن حقل في كل الكلاسات
    for (Scope *c = sc->first_child; c; c = c->next_sibling) {   // كل نطاق ابن
        if (c->kind == SCOPE_CLASS) {                            // لو جسم كلاس
            int idx = 0;                                         // ترتيب الحقل
            for (Symbol *s = c->head; s; s = s->next) {          // كل الرموز
                if (s->kind != SYM_VAL && s->kind != SYM_VAR) continue;   // نتخطوا غير الخصائص
                if (strcmp(s->name, name) == 0) return idx;      // لقيناه
                idx++;                                           // الحقل التالي
            }                                                    // نهاية الرموز
        }                                                        // نهاية الشرط
        int r = find_field_in(c, name);                          // بحث داخلي (استدعاء ذاتي)
        if (r >= 0) return r;                                    // لقيناه
    }                                                            // نهاية الأبناء
    return -1;                                                   // مش موجود
}                                                                // نهاية الدالة
 
static int field_index(const char *name) {                    // فهرس حقل بالاسم
    Scope *g = global_scope_of();                             // النطاق العام
    return (g && name) ? find_field_in(g, name) : -1;         // البحث أو -1
}                                                             // نهاية الدالة
 
/* body scope of any class / object / interface named `name` */
static Scope *class_scope_of(const char *name) {       // نطاق جسم كلاس أو أوبجكت أو واجهة
    Symbol *c = name ? lookup_symbol(name) : NULL;     // البحث عن الرمز
    if (!c || !c->scope || c->scope->kind == SCOPE_BUILTIN) return NULL;   // مش موجود أو مدمج
    if (c->kind != SYM_CLASS && c->kind != SYM_OBJECT && c->kind != SYM_INTERFACE) return NULL;   // مش نوع
    for (Scope *s = c->scope->first_child; s; s = s->next_sibling) {   // نطاقات الأبناء
        if (s->kind == SCOPE_CLASS && strcmp(s->name, name) == 0) return s;   // الجسم مباشرة
        if (s->kind == SCOPE_CTOR && strcmp(s->name, name) == 0)      /* class body is inside the ctor scope */
            for (Scope *t = s->first_child; t; t = t->next_sibling)   // ندوروا داخل الباني
                if (t->kind == SCOPE_CLASS && strcmp(t->name, name) == 0) return t;   // لقيناه
    }                                                  // نهاية الحلقة
    return NULL;                                       // مش موجود
}                                                      // نهاية الدالة
 
static int field_index_in(Scope *cs, const char *name) {          // فهرس حقل داخل كلاس معين
    int idx = 0;                                                  // العداد
    for (Symbol *s = cs ? cs->head : NULL; s; s = s->next) {      // كل الرموز
        if (s->kind != SYM_VAL && s->kind != SYM_VAR) continue;   // الخصائص بس
        if (strcmp(s->name, name) == 0) return idx;               // لقيناه
        idx++;                                                    // التالي
    }                                                             // نهاية الحلقة
    return -1;                                                    // مش موجود
}                                                                 // نهاية الدالة
 
static int is_method_of(Scope *cs, const char *name) {            // هل الاسم ميثود في الكلاس
    for (Symbol *s = cs ? cs->head : NULL; s; s = s->next)        // كل الرموز
        if (s->kind == SYM_FUNCTION && strcmp(s->name, name) == 0) return 1;   // نعم
    return 0;                                                     // لا
}                                                                 // نهاية الدالة
 
/* inside a method: an identifier that is not local but is a field of the class means this.field */
static int implicit_field(ASTNode *id) {   // هل المعرف حقل ضمني this.x
    if (!method_ctx || !cur_class_cs || !id || id->type != NODE_IDENT_EXPR || !id->name) return -1;   // مش داخل ميثود
    if (is_local(id->name)) return -1;                 // المحلي له الأولوية
    return field_index_in(cur_class_cs, id->name);     // فهرس الحقل
}                                                      // نهاية الدالة
 
/* write `val` back to the target of ++ / -- (a field needs a store, a variable an assign) */
static void assign_back(ASTNode *target_node, Operand target, Operand val) {   // إرجاع القيمة للهدف
    int idx = implicit_field(target_node);                                     // هل هو حقل
    if (idx >= 0) emit(IR_INDEX_STORE, op_ident("this"), op_int(idx), val);    // حقل: نخزنوا في الكائن
    else          emit_assign(target, val);                                    // متغير: إسناد عادي
}                                                                              // نهاية الدالة
 
/* user class named `name`? returns its body scope (else NULL) */
static Scope *user_class_scope(const char *name) {     // نطاق كلاس من تعريف المستخدم
    Symbol *c = name ? lookup_symbol(name) : NULL;     // البحث عن الرمز
    if (!c || c->kind != SYM_CLASS || !c->scope || c->scope->kind == SCOPE_BUILTIN) return NULL;   // مش كلاس مستخدم
    for (Scope *s = c->scope->first_child; s; s = s->next_sibling) {   // نطاقات الأبناء
        if (s->kind == SCOPE_CLASS && strcmp(s->name, name) == 0) return s;   // الجسم مباشرة
        if (s->kind == SCOPE_CTOR && strcmp(s->name, name) == 0)      /* class body is inside the ctor scope */
            for (Scope *t = s->first_child; t; t = t->next_sibling)   // داخل نطاق الباني
                if (t->kind == SCOPE_CLASS && strcmp(t->name, name) == 0) return t;   // لقيناه
    }                                                  // نهاية الحلقة
    return NULL;                                       // مش موجود
}                                                      // نهاية الدالة
 
static void emit_member_load(Operand res, Operand obj, const char *name) {   // قراءة عضو من كائن
    int idx = field_index(name);                              // فهرس الحقل
    if (idx >= 0) emit(IR_INDEX_LOAD, res, obj, op_int(idx)); // قراءة بالفهرس
    else {                                                    // لو مش حقل
        fprintf(stderr, "IR warning: member '%s' is not a field of a user class (unsupported by the 3AC interpreter).\n", name);   // تحذير
        emit(IR_MEMBER_LOAD, res, obj, op_ident(name));       // تعليمة قراءة عضو
    }                                                         // نهاية الشرط
}                                                             // نهاية الدالة
 
static void emit_member_store(Operand obj, const char *name, Operand val) {   // كتابة عضو
    int idx = field_index(name);                               // فهرس الحقل
    if (idx >= 0) emit(IR_INDEX_STORE, obj, op_int(idx), val); // كتابة بالفهرس
    else {                                                     // لو مش حقل
        fprintf(stderr, "IR warning: member '%s' is not a field of a user class (unsupported by the 3AC interpreter).\n", name);   // تحذير
        emit(IR_MEMBER_STORE, obj, op_ident(name), val);       // تعليمة كتابة عضو
    }                                                          // نهاية الشرط
}                                                              // نهاية الدالة
 
/* for (i in a..b) is lowered to a counting loop (the interpreter has no iterators) */
static void gen_for_range(ASTNode *node, ASTNode *range) {   // حلقة for على مدى
    Operand lbl_cond = op_label(), lbl_inc = op_label(), lbl_end = op_label();   // عناوين الحلقة
    add_local(node->name);                                        // متغير الحلقة محلي
    Operand var_op = op_ident(node->name ? node->name : "_it");   // معامل المتغير
 
    Operand lo = Generate_IR(range->children[0]);     // بداية المدى
    Operand hi_v = Generate_IR(range->children[1]);   // نهاية المدى
    Operand hi = op_temp();                           // مؤقت للنهاية
    emit_assign(hi, hi_v);                       /* upper bound evaluated once */
    emit_assign(var_op, lo);                          // المتغير = البداية
 
    push_loop(lbl_end, lbl_inc);                          // continue يروح للزيادة
    emit_label(lbl_cond);                                 // بداية الفحص
    Operand ok = op_temp();                               // نتيجة الفحص
    emit(IR_LE, ok, var_op, hi);                          // هل i <= النهاية
    emit(IR_IF_FALSE_GOTO, lbl_end, ok, op_none());       // لو لا نطلعوا
    if (node->child_count > 1) Generate_IR(node->children[1]);   // جسم الحلقة
    emit_label(lbl_inc);                         /* `continue` lands here */
    Operand nxt = op_temp();                              // القيمة الجديدة
    emit(IR_ADD, nxt, var_op, op_int(1));                 // i + 1
    emit_assign(var_op, nxt);                             // تحديث i
    emit_goto(lbl_cond);                                  // رجوع للفحص
    emit_label(lbl_end);                                  // النهاية
    pop_loop();                                           // إزالة الحلقة
}                                                         // نهاية الدالة
 
/* do { body } while (cond)  : the body always runs once; continue jumps to the test */
static void gen_do_while(ASTNode *node) {   // توليد do-while
    if (node->child_count < 2) return;      // عقدة ناقصة
    Operand lbl_body = op_label();          // عنوان الجسم
    Operand lbl_cond = op_label();          // عنوان الشرط
    Operand lbl_end  = op_label();          // عنوان النهاية
    push_loop(lbl_end, lbl_cond);           // تسجيل الحلقة
 
    emit_label(lbl_body);                              // بداية الجسم
    Generate_IR(node->children[0]);                    // توليد الجسم
    emit_label(lbl_cond);                              // بداية الشرط
    Operand cond = Generate_IR(node->children[1]);     // حساب الشرط
    emit(IR_IF_TRUE_GOTO, lbl_body, cond, op_none());  // لو صح نعاودوا
    emit_label(lbl_end);                               // النهاية
 
    pop_loop();                             // إزالة الحلقة
}                                           // نهاية الدالة
 
/* the parser encodes  when  as NODE_IF_STMT named "when":
 *   children = [subject]?  +  STMT_LIST of entries
 *   entry    = BLOCK{ ARG_LIST(conditions), body }  |  BLOCK named "else"{ body }
 * with a subject each condition means  subject == cond,
 * without a subject each condition is a Boolean expression. */
static Operand gen_when(ASTNode *node) {             // توليد when
    ASTNode *subject = NULL, *entries = NULL;        // الموضوع والفروع
    if (node->child_count >= 2) { subject = node->children[0]; entries = node->children[1]; }   // فيه موضوع
    else if (node->child_count == 1) entries = node->children[0];   // بدون موضوع
 
    Operand res = op_temp();          // نتيجة when
    Operand end = op_label();         // عنوان النهاية
    emit_assign(res, op_null());      // قيمة أولية
 
    Operand subj = op_none();                        // قيمة الموضوع
    if (subject) {                                   /* evaluate the subject once */
        Operand v = Generate_IR(subject);            // حسابه
        subj = op_temp();                            // مؤقت له
        emit_assign(subj, v);                        // حفظه
    }                                                // نهاية الشرط
 
    for (size_t i = 0; entries && i < entries->child_count; i++) {   // كل فرع
        ASTNode *e = entries->children[i];                           // الفرع الحالي
 
        if (e->name && strcmp(e->name, "else") == 0) {       // فرع else
            if (e->child_count > 0) {                        // لو له جسم
                Operand v = Generate_IR(e->children[0]);     // توليده
                if (v.type != OP_NONE) emit_assign(res, v);  // حفظ قيمته
            }                                                // نهاية الشرط
            emit_goto(end);                                  // قفز للنهاية
            continue;                                        // الفرع التالي
        }                                                    // نهاية else
 
        Operand body_lbl = op_label();                               // عنوان الجسم
        Operand next_lbl = op_label();                               // عنوان الفرع التالي
        ASTNode *conds = e->child_count > 0 ? e->children[0] : NULL; // الشروط
        ASTNode *body  = e->child_count > 1 ? e->children[1] : NULL; // الجسم
 
        for (size_t k = 0; conds && k < conds->child_count; k++) {   // كل شرط
            Operand cv = Generate_IR(conds->children[k]);            // حسابه
            if (subject) {                                           // لو فيه موضوع
                Operand t = op_temp();                               // مؤقت
                emit(IR_EQ, t, subj, cv);                            // الموضوع == الشرط
                cv = t;                                              // هذا هو الشرط
            }                                                        // نهاية الشرط
            emit(IR_IF_TRUE_GOTO, body_lbl, cv, op_none());          // لو تحقق ندخلوا الجسم
        }                                               // نهاية الشروط
        emit_goto(next_lbl);                            // ما تحقق شي
        emit_label(body_lbl);                           // بداية الجسم
        if (body) {                                     // لو فيه جسم
            Operand v = Generate_IR(body);              // توليده
            if (v.type != OP_NONE) emit_assign(res, v); // حفظ القيمة
        }                                               // نهاية الشرط
        emit_goto(end);                                 // قفز للنهاية
        emit_label(next_lbl);                           // بداية الفرع التالي
    }                                                   // نهاية الفروع
    emit_label(end);                                    // نهاية when
    return res;                                         // النتيجة
}                                                       // نهاية الدالة
 
/* ---------------------------------------------------------------------
 *  Main IR generation
 * ------------------------------------------------------------------- */
Operand Generate_IR(ASTNode *node) {   // الدالة الرئيسية: تولد كود لأي عقدة
    if (!node) return op_none();       // عقدة فارغة
 
    switch (node->type) {              // حسب نوع العقدة
 
    /* 1) Program / Lists / Blocks */
    case NODE_PROGRAM:                 // البرنامج
    case NODE_DECL_LIST:               // قائمة تعريفات
    case NODE_STMT_LIST:               // قائمة جمل
    case NODE_BLOCK:                   // بلوك
    case NODE_EXPR_STMT: {             // جملة تعبير
        Operand last = op_none();      // آخر قيمة
        for (size_t i = 0; i < node->child_count; i++)   // كل الأبناء
            last = Generate_IR(node->children[i]);       // توليد كل واحد
        /* الـ expression statement يرجع قيمة آخر تعبير (للـ lambda/if كـ expression) */
        return node->type == NODE_EXPR_STMT ? last : op_none();   // القيمة للتعبير بس
    }                                  // نهاية الحالة
 
    /* parameters are declarations only (no code) */
    case NODE_PARAM_LIST:              // قائمة المعاملات
    case NODE_PARAM:                   // معامل
        return op_none();              // ما تولد كود
 
    /* 2) Classes / Interfaces / Objects */
    case NODE_CLASS_DECL:              // كلاس
    case NODE_INTERFACE_DECL:          // واجهة
    case NODE_OBJECT_DECL: {           // أوبجكت
        /* a class is not code: only its methods (and nested classes) are emitted;
           property initializers belong to construction, not to the global code */
        Scope *saved_cs = cur_class_cs;              // حفظ السياق السابق
        cur_class_cs = class_scope_of(node->name);   // سياق الكلاس الحالي
        for (size_t i = 0; i < node->child_count; i++) {             // أبناء الكلاس
            ASTNode *body = node->children[i];                       // الابن
            for (size_t j = 0; body && j < body->child_count; j++) { // محتوياته
                ASTNode *m = body->children[j];                      // العضو
                if (m->type == NODE_FUN_DECL || m->type == NODE_CLASS_DECL ||            // دالة أو كلاس
                    m->type == NODE_INTERFACE_DECL || m->type == NODE_OBJECT_DECL)       // أو واجهة أو أوبجكت
                    Generate_IR(m);                                  // نولدوا كوده
            }                                                        // نهاية الأعضاء
        }                                                            // نهاية الأبناء
        cur_class_cs = saved_cs;       // استرجاع السياق
        return op_none();              // ما فيش قيمة
    }                                  // نهاية الحالة
 
    /* 3) Function declaration */
    case NODE_FUN_DECL: {                      // تعريف دالة
        IRList *prev_list = current_list;      // حفظ القائمة الحالية
        int prev_main = is_in_main_function;   // حفظ حالة main
 
        is_in_main_function = (node->name && strcmp(node->name, "main") == 0);   // هل هي main
        current_list = is_in_main_function ? &main_list : &other_list;           // اختيار القائمة
 
        int saved_locals = nlocals, saved_method = method_ctx;   // حفظ السياق
        method_ctx = (cur_class_cs != NULL && fun_depth_ir == 0);   // هل هي ميثود
        fun_depth_ir++;                                             // دخلنا دالة
 
        emit_label(op_label_named(node->name ? node->name : "fun"));   // عنوان الدالة
 
        /* the caller pushes arguments with PARAM; the callee receives them as ARG0, ARG1, ...
           (a method gets its receiver as ARG0, then the declared parameters) */
        int argi = 0;                                      // رقم المعامل
        if (method_ctx) {                                  // لو ميثود
            emit_assign(op_ident("this"), op_ident("ARG0"));   // this هو أول معامل
            add_local("this");                             // تسجيل this
            argi = 1;                                      // الباقي من 1
        }                                                  // نهاية الشرط
        for (size_t i = 0; i < node->child_count; i++) {   // ندوروا قائمة المعاملات
            ASTNode *pl = node->children[i];               // الابن
            if (pl->type != NODE_PARAM_LIST) continue;     // نتخطوا غيرها
            for (size_t k = 0; k < pl->child_count; k++) { // كل معامل
                char argname[16];                          // اسم ARG
                snprintf(argname, sizeof argname, "ARG%d", argi++);   // تكوينه
                if (pl->children[k]->name) {                          // لو له اسم
                    emit_assign(op_ident(pl->children[k]->name), op_ident(argname));   // المعامل = ARG
                    add_local(pl->children[k]->name);                 // تسجيله محلي
                }                                          // نهاية الشرط
            }                                              // نهاية المعاملات
        }                                                  // نهاية الأبناء
        for (size_t i = 0; i < node->child_count; i++)     // باقي الأبناء
            if (node->children[i]->type != NODE_PARAM_LIST) Generate_IR(node->children[i]);   // جسم الدالة
 
        fun_depth_ir--;                                    // خرجنا من الدالة
        nlocals = saved_locals; method_ctx = saved_method; // استرجاع السياق
 
        /* implicit return/halt only if the function does not already end with a jump */
        Instruction *last = current_list->tail;            // آخر تعليمة
        int ends_with_jump = last && (last->opcode == IR_RETURN || last->opcode == IR_HALT ||   // رجوع أو إيقاف
                                      last->opcode == IR_THROW  || last->opcode == IR_GOTO);    // أو رمي أو قفز
        if (!ends_with_jump) {                                                // لو ما انتهتش بقفز
            if (is_in_main_function) emit(IR_HALT, op_none(), op_none(), op_none());     // main توقف البرنامج
            else                     emit(IR_RETURN, op_none(), op_none(), op_none());   // غيرها ترجع
        }                                                  // نهاية الشرط
 
        current_list = prev_list;          // استرجاع القائمة
        is_in_main_function = prev_main;   // استرجاع الحالة
        return op_none();                  // ما فيش قيمة
    }                                      // نهاية الحالة
 
    /* 4) val / var */
    case NODE_VAR_DECL: {                  // تعريف متغير
        add_local(node->name);             // تسجيله محلي
        Operand var_op = op_ident(node->name ? node->name : "_var");   // معامل المتغير
        if (node->child_count > 0) {                        // لو له قيمة
            Operand init = Generate_IR(node->children[0]);  // حسابها
            emit_assign(var_op, init);                      // إسنادها
        } else {                                            // وإلا
            emit_assign(var_op, op_null());                 // null
        }                                                   // نهاية الشرط
        return var_op;                                      // إرجاع المتغير
    }                                                       // نهاية الحالة
 
    /* 5) Assignment (=, +=, -=, *=, /=, %=) */
    case NODE_ASSIGN_STMT: {                             // جملة إسناد
        if (node->child_count < 2) return op_none();     // عقدة ناقصة
        ASTNode *lhs = node->children[0];                // الطرف الأيسر
        OpCode cop = compound_opcode(node->name);        // العملية المركبة
        Operand rhs = Generate_IR(node->children[1]);    // حساب الأيمن
 
        if (lhs->type == NODE_INDEX_EXPR && lhs->child_count >= 2) {   // الهدف عنصر مصفوفة
            Operand arr = Generate_IR(lhs->children[0]);               // المصفوفة
            Operand idx = Generate_IR(lhs->children[1]);               // الفهرس
            if (cop != IR_NOP) {                                       // لو مركب
                Operand cur = op_temp(), val = op_temp();              // مؤقتين
                emit(IR_INDEX_LOAD, cur, arr, idx);                    // القيمة الحالية
                emit(cop, val, cur, rhs);                              // الحساب
                rhs = val;                                             // الناتج
            }                                                          // نهاية الشرط
            emit(IR_INDEX_STORE, arr, idx, rhs);                       // التخزين
            return rhs;                                                // إرجاع القيمة
        }                                                              // نهاية الحالة
        if (lhs->type == NODE_MEMBER_EXPR && lhs->child_count >= 1) {  // الهدف عضو كائن
            Operand obj = Generate_IR(lhs->children[0]);               // الكائن
            const char *mname = lhs->name ? lhs->name : "";            // اسم العضو
            if (cop != IR_NOP) {                                       // لو مركب
                Operand cur = op_temp(), val = op_temp();              // مؤقتين
                emit_member_load(cur, obj, mname);                     // القيمة الحالية
                emit(cop, val, cur, rhs);                              // الحساب
                rhs = val;                                             // الناتج
            }                                                          // نهاية الشرط
            emit_member_store(obj, mname, rhs);                        // التخزين
            return rhs;                                                // إرجاع القيمة
        }                                                              // نهاية الحالة
 
        int fidx = implicit_field(lhs);                    // هل الهدف حقل ضمني
        if (fidx >= 0) {                                   /* field = value  ->  this[idx] = value */
            if (cop != IR_NOP) {                                       // لو مركب
                Operand cur = op_temp(), val = op_temp();              // مؤقتين
                emit(IR_INDEX_LOAD, cur, op_ident("this"), op_int(fidx));   // القيمة الحالية
                emit(cop, val, cur, rhs);                              // الحساب
                rhs = val;                                             // الناتج
            }                                                          // نهاية الشرط
            emit(IR_INDEX_STORE, op_ident("this"), op_int(fidx), rhs); // التخزين في الكائن
            return rhs;                                                // إرجاع القيمة
        }                                                              // نهاية الحالة
 
        Operand lhs_op = Generate_IR(lhs);       // متغير عادي
        if (cop != IR_NOP) {                     // لو مركب
            Operand tmp = op_temp();             // مؤقت
            emit(cop, tmp, lhs_op, rhs);         // الحساب
            emit_assign(lhs_op, tmp);            // الإسناد
        } else {                                 // وإلا
            emit_assign(lhs_op, rhs);            // إسناد مباشر
        }                                        // نهاية الشرط
        return lhs_op;                           // إرجاع المتغير
    }                                            // نهاية الحالة
 
    /* 6) Return */
    case NODE_RETURN_STMT: {                     // جملة return
        if (node->child_count > 0) {                         // لو ترجع قيمة
            Operand v = Generate_IR(node->children[0]);      // حسابها
            emit(IR_RETURN, op_none(), v, op_none());        // رجوع بها
        } else if (is_in_main_function) {                    // return في main
            emit(IR_HALT, op_none(), op_none(), op_none());  // إيقاف
        } else {                                             // غير ذلك
            emit(IR_RETURN, op_none(), op_none(), op_none());   // رجوع بدون قيمة
        }                                                    // نهاية الشرط
        return op_none();                                    // ما فيش قيمة
    }                                                        // نهاية الحالة
 
    /* 7) If / when (statement أو expression) */
    case NODE_IF_STMT: {                                     // if أو when
        if (node->name && strcmp(node->name, "when") == 0) return gen_when(node);   // لو when
        if (node->child_count == 0) return op_none();        // عقدة فارغة
        int has_else = node->child_count > 2;                // هل فيه else
        Operand res = has_else ? op_temp() : op_none();      // نتيجة if
        Operand label_else = op_label();                     // عنوان else
        Operand label_end  = has_else ? op_label() : op_none();   // عنوان النهاية
 
        Operand cond = Generate_IR(node->children[0]);             // حساب الشرط
        emit(IR_IF_FALSE_GOTO, label_else, cond, op_none());       // لو خطأ نقفزوا
 
        if (node->child_count > 1) {                               // لو فيه then
            Operand v = Generate_IR(node->children[1]);            // توليده
            if (has_else && v.type != OP_NONE) emit_assign(res, v);   // حفظ قيمته
        }                                                          // نهاية الشرط
        if (has_else) {                                            // فيه else
            emit_goto(label_end);                                  // تخطي else
            emit_label(label_else);                                // بداية else
            Operand v = Generate_IR(node->children[2]);            // توليده
            if (v.type != OP_NONE) emit_assign(res, v);            // حفظ قيمته
            emit_label(label_end);                                 // النهاية
        } else {                                                   // بدون else
            emit_label(label_else);                                // النهاية
        }                                                          // نهاية الشرط
        return res;                                                // النتيجة
    }                                                              // نهاية الحالة
 
    /* 8) While */
    case NODE_WHILE_STMT: {                                // حلقة while
        if (node->child_count < 2) return op_none();       // عقدة ناقصة
        Operand lbl_cond = op_label();                     // عنوان الشرط
        Operand lbl_end  = op_label();                     // عنوان النهاية
        push_loop(lbl_end, lbl_cond);                      // تسجيل الحلقة
 
        emit_label(lbl_cond);                              // بداية الشرط
        Operand cond = Generate_IR(node->children[0]);     // حسابه
        emit(IR_IF_FALSE_GOTO, lbl_end, cond, op_none());  // لو خطأ نطلعوا
        Generate_IR(node->children[1]);                    // الجسم
        emit_goto(lbl_cond);                               // رجوع للشرط
        emit_label(lbl_end);                               // النهاية
 
        pop_loop();                                        // إزالة الحلقة
        return op_none();                                  // ما فيش قيمة
    }                                                      // نهاية الحالة
 
    /* 8b) Do-while */
    case NODE_DO_WHILE_STMT:           // حلقة do-while
        gen_do_while(node);            // توليدها
        return op_none();              // ما فيش قيمة
 
    /* 9) For */
    case NODE_FOR_STMT:                // حلقة for
        gen_for(node);                 // توليدها
        return op_none();              // ما فيش قيمة
 
    /* 9b) break / continue */
    case NODE_BREAK_STMT:                                             // break
        if (loop_depth > 0) emit_goto(break_stack[loop_depth - 1]);   // قفز لنهاية الحلقة
        else fprintf(stderr, "IR warning: 'break' outside of a loop.\n");   // خارج حلقة
        return op_none();                                             // ما فيش قيمة
 
    case NODE_CONTINUE_STMT:                                             // continue
        if (loop_depth > 0) emit_goto(continue_stack[loop_depth - 1]);   // قفز للتكرار التالي
        else fprintf(stderr, "IR warning: 'continue' outside of a loop.\n");   // خارج حلقة
        return op_none();                                                // ما فيش قيمة
 
    /* 9c) throw */
    case NODE_THROW_STMT: {                                // throw
        /* no exceptions in the 3AC interpreter: an uncaught throw prints and stops */
        Operand v = node->child_count > 0 ? Generate_IR(node->children[0]) : op_none();   // القيمة المرمية
        emit(IR_PRINT, op_none(), v, op_none());           // طباعتها
        emit(IR_HALT, op_none(), op_none(), op_none());    // إيقاف البرنامج
        return op_none();                                  // ما فيش قيمة
    }                                                      // نهاية الحالة
 
    /* 10) Try / Catch (توليد الـ children بالترتيب؛ exception tables خارج نطاق الـ IR الحالي) */
    case NODE_TRY_STMT:                                    // try
        /* nothing can throw at run time, so the catch clauses never run:
           emit the try block and the finally block only */
        for (size_t i = 0; i < node->child_count; i++) {   // أبناء try
            ASTNode *c = node->children[i];                // الابن
            if (c->type == NODE_STMT_LIST) continue;           /* catch clauses */
            Generate_IR(c);                                // توليد try و finally
        }                                                  // نهاية الحلقة
        return op_none();                                  // ما فيش قيمة
    case NODE_CATCH_CLAUSE:                                // catch
        return op_none();                                  // ما يتولدش
 
    /* 11) Binary expressions */
    case NODE_BINARY_EXPR: {                               // تعبير ثنائي
        if (node->child_count < 2) return op_none();       // عقدة ناقصة
        const char *op = node->name ? node->name : "";     // رمز العملية
 
        if (strcmp(op, "&&") == 0) return gen_short_circuit(node, 1);   // و
        if (strcmp(op, "||") == 0) return gen_short_circuit(node, 0);   // أو
        if (strcmp(op, "?:") == 0) return gen_elvis(node);              // elvis
 
        OpCode opc = binary_opcode(op);                    // الـ opcode
 
        if (opc == IR_IN || opc == IR_NOT_IN) {            // in أو !in
            ASTNode *r = node->children[1];                // الطرف الأيمن
            if (r->type == NODE_BINARY_EXPR && r->name && !strcmp(r->name, "..") && r->child_count >= 2) {   // مدى
                /* x in a..b   ==   x >= a && x <= b */
                Operand x  = Generate_IR(node->children[0]);   // القيمة
                Operand lo = Generate_IR(r->children[0]);      // البداية
                Operand hi = Generate_IR(r->children[1]);      // النهاية
                Operand res = op_temp(), end = op_label(), t2 = op_temp();   // مؤقتات وعنوان
                emit(IR_GE, res, x, lo);                       // x >= البداية
                emit(IR_IF_FALSE_GOTO, end, res, op_none());   // لو خطأ خلاص
                emit(IR_LE, t2, x, hi);                        // x <= النهاية
                emit_assign(res, t2);                          // النتيجة
                emit_label(end);                               // النهاية
                if (opc == IR_NOT_IN) { Operand n = op_temp(); emit(IR_EQ, n, res, op_bool(0)); return n; }   // عكسها
                return res;                                    // النتيجة
            }                                                  // نهاية المدى
            fprintf(stderr, "IR warning: 'in' is supported only with a range (a..b).\n");   // تحذير
        }                                                      // نهاية in
        if (opc == IR_AS || opc == IR_AS_SAFE) {              /* no run-time types: a no-op */
            return Generate_IR(node->children[0]);             // القيمة كما هي
        }                                                      // نهاية as
        if (opc == IR_IS || opc == IR_NOT_IS)                  // is
            fprintf(stderr, "IR warning: 'is' needs run-time type information (not in the 3AC interpreter).\n");   // تحذير
        if (opc == IR_RANGE)                                   // مدى لوحده
            fprintf(stderr, "IR warning: a range value outside 'for' / 'in' is not supported.\n");   // تحذير
 
        Operand a1 = Generate_IR(node->children[0]);           // الأيسر
        Operand a2;                                            // الأيمن
        if (is_type_op(opc) && node->children[1] && node->children[1]->name)   // لو نوع
            a2 = op_type(node->children[1]->name);   /* الـ type مش قيمة */
        else                                                   // وإلا
            a2 = Generate_IR(node->children[1]);               // حساب الأيمن
 
        if (opc == IR_NOP) fprintf(stderr, "IR warning: unknown binary operator '%s'.\n", op);   // غير معروف
        Operand res = op_temp();                               // النتيجة
        emit(opc, res, a1, a2);                                // التعليمة
        return res;                                            // إرجاعها
    }                                                          // نهاية الحالة
 
    /* 12) Unary expressions */
    case NODE_UNARY_EXPR: {                                    // تعبير أحادي
        if (node->child_count < 1) return op_none();           // عقدة ناقصة
        const char *op = node->name ? node->name : "";         // الرمز
        Operand target = Generate_IR(node->children[0]);       // الطرف
 
        if (!strcmp(op, "++(pre)") || !strcmp(op, "--(pre)")) {   // ++x أو --x
            Operand tmp = op_temp();                              // مؤقت
            emit(op[0] == '+' ? IR_ADD : IR_SUB, tmp, target, op_int(1));   // زيادة أو نقص 1
            assign_back(node->children[0], target, tmp);          // حفظ
            return tmp;                                        // القيمة الجديدة
        }                                                         // نهاية الشرط
        if (!strcmp(op, "++(post)") || !strcmp(op, "--(post)")) { // x++ أو x--
            Operand old = op_temp();                              // للقيمة القديمة
            emit_assign(old, target);                             // حفظها
            Operand tmp = op_temp();                              // مؤقت
            emit(op[0] == '+' ? IR_ADD : IR_SUB, tmp, target, op_int(1));   // الحساب
            assign_back(node->children[0], target, tmp);          // حفظ الجديدة
            return old;                                           // نرجعوا القديمة
        }                                                         // نهاية الشرط
 
        /* the 3AC language has no unary instructions: lower them */
        if (!strcmp(op, "-"))  { Operand r = op_temp(); emit(IR_SUB, r, op_int(0), target); return r; }   // 0 - x
        if (!strcmp(op, "+") || !strcmp(op, "!!")) { Operand r = op_temp(); emit_assign(r, target); return r; }   // نسخ
        if (!strcmp(op, "!"))  { Operand r = op_temp(); emit(IR_EQ, r, target, op_bool(0)); return r; }   // x == false
 
        OpCode opc = !strcmp(op, "-")  ? IR_UNARY_MINUS :             // سالب
                     !strcmp(op, "+")  ? IR_UNARY_PLUS  :             // موجب
                     !strcmp(op, "!")  ? IR_NOT         :             // نفي
                     !strcmp(op, "!!") ? IR_NOT_NULL    : IR_NOP;     // !! أو غير معروف
        if (opc == IR_NOP) fprintf(stderr, "IR warning: unknown unary operator '%s'.\n", op);   // تحذير
        Operand res = op_temp();                                      // النتيجة
        emit(opc, res, target, op_none());                            // التعليمة
        return res;                                                   // إرجاعها
    }                                                                 // نهاية الحالة
 
    /* 13) Function call */
    case NODE_CALL_EXPR: {                                 // استدعاء دالة
        if (node->child_count == 0) return op_none();      // عقدة فارغة
        ASTNode *callee = node->children[0];               // المستدعى
        ASTNode *argn = (node->child_count > 1 && node->children[1]->type == NODE_ARG_LIST) ? node->children[1] : NULL;   // المعاملات
        size_t nargs = argn ? argn->child_count : 0;       // عددها
 
        if (callee->type == NODE_IDENT_EXPR && callee->name) {   // استدعاء بالاسم
            const char *fn = callee->name;                       // اسم الدالة
 
            /* println(x) / print(x)  ->  PRINT */
            if (!strcmp(fn, "println") || !strcmp(fn, "print")) {   // طباعة
                if (nargs == 0) emit(IR_PRINT, op_none(), op_string(""), op_none());   // سطر فاضي
                for (size_t i = 0; i < nargs; i++) {                // كل معامل
                    Operand v = Generate_IR(argn->children[i]);     // حسابه
                    emit(IR_PRINT, op_none(), v, op_none());        // طباعته
                }                                                   // نهاية الحلقة
                return op_none();                                   // ما فيش قيمة
            }                                                       // نهاية الطباعة
            /* arrayOf(a, b, c) / intArrayOf / listOf ...  ->  heap block */
            if (!strcmp(fn, "arrayOf") || !strcmp(fn, "intArrayOf") || !strcmp(fn, "listOf") ||   // دوال المصفوفات
                !strcmp(fn, "mutableListOf")) {                     // والقائمة
                Operand arr = op_temp();                            // المصفوفة
                emit(IR_ALLOC_OBJ, arr, op_int((long long)nargs), op_none());   // حجز الخانات
                for (size_t i = 0; i < nargs; i++) {                // كل عنصر
                    Operand v = Generate_IR(argn->children[i]);     // حسابه
                    emit(IR_INDEX_STORE, arr, op_int((long long)i), v);   // تخزينه
                }                                                   // نهاية الحلقة
                return arr;                                         // إرجاع المصفوفة
            }                                                       // نهاية الشرط
            /* IntArray(n)  ->  ALLOC_HEAP n cells */
            if (!strcmp(fn, "IntArray") && nargs == 1) {            // مصفوفة بحجم
                Operand n = Generate_IR(argn->children[0]);         // الحجم
                Operand arr = op_temp();                            // المصفوفة
                emit(IR_ALLOC_OBJ, arr, n, op_none());              // حجزها
                return arr;                                         // إرجاعها
            }                                                       // نهاية الشرط
            /* Person(a, b)  ->  object on the heap, ctor args stored in the fields in order */
            Scope *cs = user_class_scope(fn);                       // هل هو كلاس
            if (cs) {                                               // إنشاء كائن
                Operand obj = op_temp();                            // الكائن
                emit(IR_ALLOC_OBJ, obj, op_int(class_field_count(cs)), op_none());   // حجز الحقول
                for (size_t i = 0; i < nargs; i++) {                // معاملات الباني
                    Operand v = Generate_IR(argn->children[i]);     // حسابها
                    emit(IR_INDEX_STORE, obj, op_int((long long)i), v);   // تخزينها في الحقول
                }                                                   // نهاية الحلقة
                return obj;                                         // إرجاع الكائن
            }                                                       // نهاية الشرط
        }                                                           // نهاية الاستدعاء بالاسم
 
        /* helper()  inside a method of the same class  ->  CALL with `this` as ARG0 */
        if (callee->type == NODE_IDENT_EXPR && callee->name && method_ctx && is_method_of(cur_class_cs, callee->name)) {   // ميثود من نفس الكلاس
            Operand *mv = (Operand *)malloc((nargs ? nargs : 1) * sizeof(Operand));   // مصفوفة للقيم
            if (!mv) { fprintf(stderr, "Out of memory.\n"); exit(1); }                // فشل الحجز
            for (size_t i = 0; i < nargs; i++) mv[i] = Generate_IR(argn->children[i]);   // حساب القيم
            emit(IR_PARAM, op_none(), op_ident("this"), op_none());                   // تمرير this
            for (size_t i = 0; i < nargs; i++) emit(IR_PARAM, op_none(), mv[i], op_none());   // تمرير القيم
            free(mv);                                          // تحرير المصفوفة
            Operand res = op_temp();                           // الناتج
            emit(IR_CALL, res, op_ident(callee->name), op_int((long long)nargs + 1));   // الاستدعاء
            return res;                                        // إرجاع الناتج
        }                                                      // نهاية الشرط
 
        /* obj.method(args)  ->  CALL method with obj as the first PARAM */
        if (callee->type == NODE_MEMBER_EXPR && callee->child_count > 0 && callee->name) {   // استدعاء على كائن
            Operand recv = Generate_IR(callee->children[0]);   // الكائن
            Operand *mv = (Operand *)malloc((nargs ? nargs : 1) * sizeof(Operand));   // مصفوفة للقيم
            if (!mv) { fprintf(stderr, "Out of memory.\n"); exit(1); }                // فشل الحجز
            for (size_t i = 0; i < nargs; i++) mv[i] = Generate_IR(argn->children[i]);   // حساب القيم
            emit(IR_PARAM, op_none(), recv, op_none());        // تمرير الكائن أولا
            for (size_t i = 0; i < nargs; i++) emit(IR_PARAM, op_none(), mv[i], op_none());   // ثم القيم
            free(mv);                                          // تحرير المصفوفة
            Operand res = op_temp();                           // الناتج
            emit(IR_CALL, res, op_ident(callee->name), op_int((long long)nargs + 1));   // الاستدعاء
            return res;                                        // إرجاع الناتج
        }                                                      // نهاية الشرط
 
        Operand func = Generate_IR(callee);                    // استدعاء عادي: الدالة
        int num_args = 0;                                      // عداد المعاملات
 
        if (node->child_count > 1 && node->children[1]->type == NODE_ARG_LIST) {   // فيه معاملات
            ASTNode *args = node->children[1];                 // قائمتها
            /* نقيّم كل الـ args أولا ثم نصدر PARAM (يمنع تداخل PARAM مع calls متداخلة) */
            Operand *vals = (Operand *)malloc((args->child_count ? args->child_count : 1) * sizeof(Operand));   // مصفوفة للقيم
            if (!vals) { fprintf(stderr, "Out of memory.\n"); exit(1); }   // فشل الحجز
            for (size_t i = 0; i < args->child_count; i++)     // كل معامل
                vals[i] = Generate_IR(args->children[i]);      // حسابه
            for (size_t i = 0; i < args->child_count; i++) {   // بعدين
                emit(IR_PARAM, op_none(), vals[i], op_none()); // تمريره
                num_args++;                                    // زيادة العدد
            }                                                  // نهاية الحلقة
            free(vals);                                        // تحرير المصفوفة
        }                                                      // نهاية الشرط
 
        Operand res = op_temp();                               // الناتج
        emit(IR_CALL, res, func, op_int(num_args));            // الاستدعاء
        return res;                                            // إرجاعه
    }                                                          // نهاية الحالة
 
    /* 14) Member / Index access */
    case NODE_MEMBER_EXPR: {                                   // obj.prop
        if (node->child_count == 0) return op_none();          // عقدة فارغة
        Operand obj = Generate_IR(node->children[0]);          // الكائن
        Operand res = op_temp();                               // الناتج
        if (node->type_name && strcmp(node->type_name, "?.") == 0) {   // وصول آمن
            /* a?.b  ==  if (a == null) null else a.b */
            Operand end = op_label(), is_null = op_temp(), val = op_temp();   // مؤقتات وعنوان
            emit_assign(res, op_null());                       // الافتراضي null
            emit(IR_EQ, is_null, obj, op_null());              // هل الكائن null
            emit(IR_IF_TRUE_GOTO, end, is_null, op_none());    // لو نعم نتخطوا
            emit_member_load(val, obj, node->name ? node->name : "");   // قراءة العضو
            emit_assign(res, val);                             // حفظه
            emit_label(end);                                   // النهاية
            return res;                                        // الناتج
        }                                                      // نهاية الشرط
        emit_member_load(res, obj, node->name ? node->name : "");   // وصول عادي
        return res;                                            // الناتج
    }                                                          // نهاية الحالة
    case NODE_INDEX_EXPR: {                                    // arr[i]
        if (node->child_count < 2) return op_none();           // عقدة ناقصة
        Operand arr = Generate_IR(node->children[0]);          // المصفوفة
        Operand idx = Generate_IR(node->children[1]);          // الفهرس
        Operand res = op_temp();                               // الناتج
        emit(IR_INDEX_LOAD, res, arr, idx);                    // القراءة
        return res;                                            // الناتج
    }                                                          // نهاية الحالة
 
    /* 15) Identifiers & literals */
    case NODE_IDENT_EXPR: {                                    // معرف
        int idx = implicit_field(node);                        // هل هو حقل
        if (idx >= 0) {                                        // حقل في الكائن
            Operand r = op_temp();                             // مؤقت
            emit(IR_INDEX_LOAD, r, op_ident("this"), op_int(idx));   // قراءته من this
            return r;                                          // قيمته
        }                                                      // نهاية الشرط
        return op_ident(node->name);                           // متغير عادي
    }                                                          // نهاية الحالة
    case NODE_INT_LITERAL:    return op_int(node->int_val);          // رقم صحيح
    case NODE_FLOAT_LITERAL:  return op_float(node->float_val);      // رقم عشري
    case NODE_STRING_LITERAL: return op_string(node->str_val);       // نص
    case NODE_BOOL_LITERAL:   return op_bool((int)node->int_val);    // منطقي
    case NODE_NULL_LITERAL:   return op_null();                      // null
 
    default: {                                                 // أي عقدة أخرى
        Operand last = op_none();                              // آخر قيمة
        for (size_t i = 0; i < node->child_count; i++)         // كل الأبناء
            last = Generate_IR(node->children[i]);             // توليدهم
        return last;                                           // آخر قيمة
    }                                                          // نهاية الحالة
    }                                                          // نهاية switch
}                                                              // نهاية Generate_IR
 