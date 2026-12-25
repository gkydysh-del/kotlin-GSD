# -----------------------------------------------------------------------------
# Makefile لمترجم Kotlin
# -----------------------------------------------------------------------------

# --- تعريف المترجم والأدوات ---
# مترجم لغة C
CC = gcc
# أداة توليد المحلل النحوي
YACC = bison
# أداة توليد المحلل اللغوي
LEX = flex

# --- خيارات الترجمة ---
# -g معلومات التنقيح، -Wall التحذيرات الشائعة
# -I. البحث عن ملفات h في المجلد الحالي
# -MMD -MP توليد ملفات الاعتماد (.d)
CFLAGS = -g -Wall -I. -MMD -MP

# خيارات الربط: -lm تربط مكتبة الرياضيات
LDFLAGS = -lm

# --- تعريف الملفات ---
# اسم البرنامج النهائي
TARGET = kotlin_compiler

# ملفات C المكتوبة باليد (main.c فيه دالة main)
# علامة \ معناها القائمة مستمرة في السطر التالي
SOURCES = \
    main.c \
    ast.c \
    symbol_table.c \
    semantics.c \
    ir_generator.c

# ملفات C اللي يولدها Bison (parser.tab.c) و Flex (lex.yy.c)
GEN_SOURCES = \
    parser.tab.c \
    lex.yy.c

# ملفات الكائن: نفس أسماء المصادر لكن بامتداد .o
OBJECTS = $(SOURCES:.c=.o) $(GEN_SOURCES:.c=.o)

# ملفات الاعتماد: باش أي تغيير في ملف h يعيد الترجمة
DEPS = $(OBJECTS:.o=.d)

# ملف الترويسة اللي يولده Bison
GEN_HEADER = parser.tab.h

# --- قواعد البناء ---

# الهدف الافتراضي: بناء البرنامج
all: $(TARGET)

# لازم ملف ترويسة Bison يكون موجود قبل ترجمة أي ملف
$(OBJECTS): | $(GEN_HEADER)

# ربط كل ملفات الكائن في برنامج واحد
$(TARGET): $(OBJECTS)
# طباعة رسالة الربط ($@ معناها اسم الهدف)
	@echo "==> Linking executable: $@"
# أمر الربط وإنشاء البرنامج
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJECTS) $(LDFLAGS)

# توليد parser.tab.c و parser.tab.h من parser.y
$(GEN_HEADER) parser.tab.c: parser.y
# طباعة رسالة التوليد
	@echo "==> Generating parser from parser.y"
# -d يولد ملف الترويسة، -v يولد تقرير parser.output
	$(YACC) -d -v parser.y

# توليد lex.yy.c من lexer.l (يحتاج تعريفات الرموز من ترويسة Bison)
lex.yy.c: lexer.l $(GEN_HEADER)
# طباعة رسالة التوليد
	@echo "==> Generating lexer from lexer.l"
# تشغيل Flex وتحديد اسم ملف الإخراج
	$(LEX) -o lex.yy.c lexer.l

# قاعدة عامة: ترجمة أي ملف .c إلى ملف .o
%.o: %.c
# طباعة اسم الملف اللي يتترجم ($< معناها أول ملف مصدر)
	@echo "==> Compiling C source: $<"
# -c ترجمة بدون ربط
	$(CC) $(CFLAGS) -c -o $@ $<

# --- قاعدة التنظيف ---
# تتنفذ بالأمر: make clean
clean:
# طباعة رسالة التنظيف
	@echo "==> Cleaning up generated files"
# حذف البرنامج وكل الملفات المولدة
	rm -f $(TARGET) $(OBJECTS) $(DEPS) $(GEN_SOURCES) $(GEN_HEADER) parser.output lex.backup *.3AC

# تضمين ملفات الاعتماد (الشرطة - تتجاهل الخطأ لو مش موجودة)
-include $(DEPS)

# all و clean أوامر وليست أسماء ملفات
.PHONY: all clean
