#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#include <linux/timekeeping.h>

static struct proc_dir_entry *proc_file;

static ssize_t procfile_read(
    struct file *file,
    char __user *buffer,
    size_t buffer_length,
    loff_t *offset)
{
    char message[64];
    size_t length;

    length = scnprintf(
        message,
        sizeof(message),
        "System uptime: %llu seconds\n",
        (unsigned long long)ktime_get_boottime_seconds()
    );

    return simple_read_from_buffer(
        buffer,
        buffer_length,
        offset,
        message,
        length
    );
}

static const struct proc_ops proc_file_ops = {
    .proc_read = procfile_read,
};

static int __init lab3_init(void)
{
    proc_file = proc_create(
        "tsulab",
        0444,
        NULL,
        &proc_file_ops
    );

    if (!proc_file)
        return -ENOMEM;

    pr_info("Welcome to the Tomsk State University\n");

    return 0;
}

static void __exit lab3_exit(void)
{
    proc_remove(proc_file);

    pr_info("Tomsk State University forever!\n");
}

module_init(lab3_init);
module_exit(lab3_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("TSU Linux kernel module");
