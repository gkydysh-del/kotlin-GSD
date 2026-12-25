#include "ast.h"      // ملف الهيدر: فيه تعريف العقدة وأنواعها
#include <stdio.h>    // للطباعة: printf و fprintf
#include <stdlib.h>   // لإدارة الذاكرة: malloc و calloc و realloc و free و exit
#include <string.h>   // لدوال النصوص: strlen و memcpy

ASTNode *ast_root = NULL;   // جذر الشجرة، فارغ في البداية

static char *ast_strdup(const char *s) {   // دالة خاصة بالملف تعمل نسخة جديدة من نص
    if (!s) return NULL;                   // لو النص فارغ نرجعوا NULL
    size_t len = strlen(s) + 1;            // طول النص زائد 1 لرمز النهاية
    char *copy = (char *)malloc(len);      // نحجزوا ذاكرة للنسخة
    if (copy) {                            // لو الحجز نجح
        memcpy(copy, s, len);              // ننسخوا النص في الذاكرة الجديدة
    }                                      // نهاية الشرط
    return copy;                           // نرجعوا النسخة
}                                          // نهاية دالة ast_strdup

ASTNode *ast_new_node(ASTNodeType type, int line) {             // الدالة الأساسية لإنشاء أي عقدة
    ASTNode *node = (ASTNode *)calloc(1, sizeof(ASTNode));      // نحجزوا عقدة وكل حقولها أصفار
    if (!node) {                                                // لو الحجز فشل
        fprintf(stderr, "Fatal: out of memory while creating AST node\n");  // نطبعوا رسالة خطأ
        exit(1);                                                // ونوقفوا البرنامج
    }                                                           // نهاية الشرط
    node->type = type;                                          // نحددوا نوع العقدة
    node->line = line;                                          // نحفظوا رقم السطر في ملف كوتلن
    node->is_mutable = -1;                                      // -1 معناها لا var ولا val
    return node;                                                // نرجعوا العقدة
}                                                               // نهاية دالة ast_new_node

ASTNode *ast_new_ident(const char *name, int line) {    // إنشاء عقدة معرف (اسم متغير أو دالة)
    ASTNode *node = ast_new_node(NODE_IDENT_EXPR, line);  // ننشئوا عقدة من نوع معرف
    node->name = ast_strdup(name);                      // نخزنوا نسخة من الاسم
    return node;                                        // نرجعوا العقدة
}                                                       // نهاية الدالة

ASTNode *ast_new_int(long long val, int line) {          // إنشاء عقدة رقم صحيح
    ASTNode *node = ast_new_node(NODE_INT_LITERAL, line);  // ننشئوا عقدة من نوع عدد صحيح
    node->int_val = val;                                 // نخزنوا قيمة الرقم
    return node;                                         // نرجعوا العقدة
}                                                        // نهاية الدالة

ASTNode *ast_new_float(double val, int line) {             // إنشاء عقدة رقم عشري
    ASTNode *node = ast_new_node(NODE_FLOAT_LITERAL, line);  // ننشئوا عقدة من نوع عدد عشري
    node->float_val = val;                                 // نخزنوا القيمة العشرية
    return node;                                           // نرجعوا العقدة
}                                                          // نهاية الدالة

ASTNode *ast_new_string(const char *val, int line) {        // إنشاء عقدة نص
    ASTNode *node = ast_new_node(NODE_STRING_LITERAL, line);  // ننشئوا عقدة من نوع نص
    node->str_val = ast_strdup(val);                        // نخزنوا نسخة من النص
    return node;                                            // نرجعوا العقدة
}                                                           // نهاية الدالة

ASTNode *ast_new_bool(int val, int line) {                // إنشاء عقدة قيمة منطقية
    ASTNode *node = ast_new_node(NODE_BOOL_LITERAL, line);  // ننشئوا عقدة من نوع منطقي
    node->int_val = val ? 1 : 0;                          // 1 معناها true و 0 معناها false
    return node;                                          // نرجعوا العقدة
}                                                         // نهاية الدالة

ASTNode *ast_new_null(int line) {                  // إنشاء عقدة null
    return ast_new_node(NODE_NULL_LITERAL, line);  // ننشئوها ونرجعوها مباشرة
}                                                  // نهاية الدالة

ASTNode *ast_new_unary(const char *op, ASTNode *operand, int line) {  // إنشاء عملية أحادية (على طرف واحد)
    ASTNode *node = ast_new_node(NODE_UNARY_EXPR, line);              // ننشئوا عقدة العملية الأحادية
    node->name = ast_strdup(op);                                      // نخزنوا رمز العملية
    ast_add_child(node, operand);                                     // نضيفوا الطرف كابن للعقدة
    return node;                                                      // نرجعوا العقدة
}                                                                     // نهاية الدالة

ASTNode *ast_new_binary(const char *op, ASTNode *left, ASTNode *right, int line) {  // إنشاء عملية ثنائية (على طرفين)
    ASTNode *node = ast_new_node(NODE_BINARY_EXPR, line);                           // ننشئوا عقدة العملية الثنائية
    node->name = ast_strdup(op);                                                    // نخزنوا رمز العملية
    ast_add_child(node, left);                                                      // الابن الأول: الطرف الأيسر
    ast_add_child(node, right);                                                     // الابن الثاني: الطرف الأيمن
    return node;                                                                    // نرجعوا العقدة
}                                                                                   // نهاية الدالة

void ast_add_child(ASTNode *parent, ASTNode *child) {   // إضافة ابن لعقدة أب
    if (!parent || !child) return;                      // لو واحد منهم فارغ ما نديروا شي

    if (parent->child_count >= parent->child_capacity) {   // لو مصفوفة الأبناء امتلت
        size_t new_cap = (parent->child_capacity == 0) ? 4 : parent->child_capacity * 2;  // السعة الجديدة: 4 أو الضعف
        ASTNode **new_arr = (ASTNode **)realloc(parent->children, new_cap * sizeof(ASTNode *));  // نكبروا المصفوفة
        if (!new_arr) {                                    // لو التكبير فشل
            fprintf(stderr, "Fatal: out of memory while resizing AST children\n");  // نطبعوا رسالة خطأ
            exit(1);                                       // ونوقفوا البرنامج
        }                                                  // نهاية شرط الفشل
        parent->children = new_arr;                        // الأب يأشر على المصفوفة الجديدة
        parent->child_capacity = new_cap;                  // نحدثوا السعة
    }                                                      // نهاية شرط الامتلاء

    parent->children[parent->child_count++] = child;       // نحطوا الابن ونزيدوا العداد
}                                                          // نهاية دالة ast_add_child

static const char *node_type_to_str(ASTNodeType type) {   // تحويل نوع العقدة إلى نص للطباعة
    switch (type) {                                       // نختاروا حسب النوع
        case NODE_PROGRAM:        return "Program";       // البرنامج
        case NODE_BLOCK:          return "Block";         // بلوك بين قوسين
        case NODE_DECL_LIST:      return "DeclList";      // قائمة تعريفات
        case NODE_STMT_LIST:      return "StmtList";      // قائمة جمل
        case NODE_ARG_LIST:       return "ArgList";       // قائمة القيم الممررة للدالة
        case NODE_PARAM_LIST:     return "ParamList";     // قائمة معاملات الدالة
        case NODE_FUN_DECL:       return "FunDecl";       // تعريف دالة
        case NODE_VAR_DECL:       return "VarDecl";       // تعريف متغير
        case NODE_CLASS_DECL:     return "ClassDecl";     // تعريف كلاس
        case NODE_INTERFACE_DECL: return "InterfaceDecl"; // تعريف واجهة
        case NODE_OBJECT_DECL:    return "ObjectDecl";    // تعريف أوبجكت
        case NODE_PARAM:          return "Param";         // معامل واحد
        case NODE_EXPR_STMT:      return "ExprStmt";      // جملة تعبير
        case NODE_RETURN_STMT:    return "ReturnStmt";    // جملة return
        case NODE_IF_STMT:        return "IfStmt";        // جملة if
        case NODE_FOR_STMT:       return "ForStmt";       // حلقة for
        case NODE_WHILE_STMT:     return "WhileStmt";     // حلقة while
        case NODE_TRY_STMT:       return "TryStmt";       // جملة try
        case NODE_CATCH_CLAUSE:   return "CatchClause";   // جزء catch
        case NODE_ASSIGN_STMT:    return "AssignStmt";    // جملة إسناد
        case NODE_BINARY_EXPR:    return "BinaryExpr";    // تعبير ثنائي
        case NODE_UNARY_EXPR:     return "UnaryExpr";     // تعبير أحادي
        case NODE_CALL_EXPR:      return "CallExpr";      // استدعاء دالة
        case NODE_MEMBER_EXPR:    return "MemberExpr";    // الوصول لعضو: obj.prop
        case NODE_INDEX_EXPR:     return "IndexExpr";     // الوصول بالفهرس: arr[i]
        case NODE_IDENT_EXPR:     return "Ident";         // معرف
        case NODE_INT_LITERAL:    return "IntLiteral";    // قيمة صحيحة
        case NODE_FLOAT_LITERAL:  return "FloatLiteral";  // قيمة عشرية
        case NODE_STRING_LITERAL: return "StringLiteral"; // قيمة نصية
        case NODE_BOOL_LITERAL:   return "BoolLiteral";   // قيمة منطقية
        case NODE_NULL_LITERAL:   return "NullLiteral";   // قيمة null
        default:                  return "UnknownNode";   // أي نوع غير مذكور
    }                                                     // نهاية switch
}                                                         // نهاية الدالة

void ast_print(const ASTNode *node, int indent) {   // طباعة الشجرة بشكل متدرج
    if (!node) return;                              // لو العقدة فارغة نرجعوا

    for (int i = 0; i < indent; i++) {              // نكرروا حسب مستوى العقدة
        printf("  ");                               // مسافتين لكل مستوى
    }                                               // نهاية الحلقة

    printf("%s", node_type_to_str(node->type));     // نطبعوا اسم نوع العقدة

    if (node->name) {                               // لو عندها اسم أو رمز عملية
        printf(" (name/op: '%s')", node->name);     // نطبعوه
    }                                               // نهاية الشرط
    if (node->type == NODE_VAR_DECL && node->is_mutable != -1) {  // لو تعريف متغير ومحدد نوعه
        printf(" [%s]", node->is_mutable ? "var" : "val");        // نطبعوا var أو val
    }                                               // نهاية الشرط
    if (node->type_name) {                          // لو نوع البيانات موجود
        printf(" : %s", node->type_name);           // نطبعوه
    }                                               // نهاية الشرط
    if (node->type == NODE_INT_LITERAL) {           // لو رقم صحيح
        printf(" = %lld", node->int_val);           // نطبعوا قيمته
    } else if (node->type == NODE_FLOAT_LITERAL) {  // لو رقم عشري
        printf(" = %g", node->float_val);           // نطبعوا قيمته
    } else if (node->type == NODE_STRING_LITERAL && node->str_val) {  // لو نص وقيمته موجودة
        printf(" = \"%s\"", node->str_val);         // نطبعوا النص بين علامتي تنصيص
    } else if (node->type == NODE_BOOL_LITERAL) {   // لو قيمة منطقية
        printf(" = %s", node->int_val ? "true" : "false");  // نطبعوا true أو false
    } else if (node->type == NODE_NULL_LITERAL) {   // لو null
        printf(" = null");                          // نطبعوا null
    }                                               // نهاية الشروط

    if (node->line > 0) {                           // لو رقم السطر معروف
        printf(" [line %d]", node->line);           // نطبعوه
    }                                               // نهاية الشرط
    printf("\n");                                   // ننزلوا لسطر جديد

    for (size_t i = 0; i < node->child_count; i++) {  // نمروا على كل الأبناء
        ast_print(node->children[i], indent + 1);     // نطبعوا كل ابن بمستوى أعمق (استدعاء ذاتي)
    }                                                 // نهاية الحلقة
}                                                     // نهاية دالة ast_print

void ast_free(ASTNode *node) {                        // تحرير ذاكرة الشجرة
    if (!node) return;                                // لو العقدة فارغة نرجعوا

    for (size_t i = 0; i < node->child_count; i++) {  // نمروا على كل الأبناء
        ast_free(node->children[i]);                  // نحرروا الأبناء أولا
    }                                                 // نهاية الحلقة
    free(node->children);                             // نحرروا مصفوفة الأبناء
    free(node->name);                                 // نحرروا الاسم
    free(node->type_name);                            // نحرروا اسم النوع
    free(node->str_val);                              // نحرروا القيمة النصية
    free(node);                                       // وأخيرا نحرروا العقدة نفسها
}                                                     // نهاية دالة ast_free