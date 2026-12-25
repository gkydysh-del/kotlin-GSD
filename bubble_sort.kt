class Student(val name: String, var grade: Int) {   // تعريف كلاس الطالب: الاسم ثابت (val) والدرجة تتغير (var)
    fun show() {                                    // دالة تعرض بيانات الطالب
        println(name)                               // طباعة اسم الطالب
        println(grade)                              // طباعة درجة الطالب
    }                                               // نهاية دالة show
}                                                   // نهاية الكلاس Student

object Sorter {                                     // أوبجكت: منه نسخة وحدة بس ونستعملوه مباشرة باسمه
    fun bubbleSort(arr: IntArray, n: Int) {         // ترتيب تصاعدي، و n هو عدد العناصر
        for (i in 0..n - 2) {                       // عدد الدورات
            for (j in 0..n - i - 2) {               // مقارنة العناصر المتجاورة
                if (arr[j] > arr[j + 1]) {          // لو الحالي أكبر من اللي بعده
                    val temp = arr[j]               // نخزنه مؤقتاً
                    arr[j] = arr[j + 1]             // الأصغر ياخذ مكانه
                    arr[j + 1] = temp               // والأكبر بعده
                }                                   // نهاية الشرط
            }                                       // نهاية الحلقة الداخلية
        }                                           // نهاية الحلقة الخارجية
    }                                               // نهاية دالة bubbleSort

    fun printArray(arr: IntArray, n: Int) {         // دالة تطبع عناصر المصفوفة
        for (i in 0..n - 1) {                       // نمروا على كل فهرس من 0 إلى n-1
            println(arr[i])                         // طباعة العنصر في سطر
        }                                           // نهاية الحلقة
    }                                               // نهاية دالة printArray
}                                                   // نهاية الأوبجكت Sorter

fun main() {                                        // الدالة الرئيسية: منها يبدأ البرنامج
    val s = Student("Ali", 85)                      // إنشاء كائن من الكلاس Student
    s.show()                                        // عرض بيانات الطالب

    val numbers = intArrayOf(64, 34, 25, 12, 22, 11, 90)  // مصفوفة الأرقام اللي نبوا نرتبوها
    val count = 7                                   // عدد عناصر المصفوفة

    println("Before sorting:")                      // طباعة عنوان "قبل الترتيب"
    Sorter.printArray(numbers, count)               // طباعة المصفوفة قبل الترتيب

    Sorter.bubbleSort(numbers, count)               // ترتيب المصفوفة بالبابل سورت

    println("After sorting:")                       // طباعة عنوان "بعد الترتيب"
    Sorter.printArray(numbers, count)               // طباعة المصفوفة بعد الترتيب
}                                                   // نهاية الدالة الرئيسية-