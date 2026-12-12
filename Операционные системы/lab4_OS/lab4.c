
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/workqueue.h>
#include <linux/delay.h>
#include <linux/random.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>

#define JOB_COUNT 5
#define MAX_ACTIVE 3

struct lab_work {
    struct work_struct work;
    int id;
    int stages;
    unsigned int delay_ms;
    int current_stage;
    int status;
};

static struct workqueue_struct *lab4_queue;
static struct proc_dir_entry *proc_file;
static struct lab_work jobs[JOB_COUNT];
static DEFINE_MUTEX(status_lock);

static void work_handler(struct work_struct *work)
{
    struct lab_work *job;
    int stage;

    job = container_of(work, struct lab_work, work);

    mutex_lock(&status_lock);
    job->status = 1;
    mutex_unlock(&status_lock);

    for (stage = 1; stage <= job->stages; stage++) {
        mutex_lock(&status_lock);
        job->current_stage = stage;
        mutex_unlock(&status_lock);

        pr_info("lab4: work %d, stage %d/%d\n",
                job->id, stage, job->stages);

        msleep(job->delay_ms);
    }

    mutex_lock(&status_lock);
    job->status = 2;
    mutex_unlock(&status_lock);

    pr_info("lab4: work %d completed\n", job->id);
}

static ssize_t procfile_read(
    struct file *file,
    char __user *buffer,
    size_t buffer_length,
    loff_t *offset)
{
    char message[512];
    int length = 0;
    int i;

    mutex_lock(&status_lock);

    length += scnprintf(message + length,
                        sizeof(message) - length,
                        "Lab4 workqueue status:\n");

    for (i = 0; i < JOB_COUNT; i++) {
        const char *status;

        if (jobs[i].status == 0)
            status = "queued";
        else if (jobs[i].status == 1)
            status = "running";
        else
            status = "completed";

        length += scnprintf(message + length,
                            sizeof(message) - length,
                            "Work %d: %s, stage %d/%d\n",
                            jobs[i].id,
                            status,
                            jobs[i].current_stage,
                            jobs[i].stages);
    }

    mutex_unlock(&status_lock);

    return simple_read_from_buffer(
        buffer, buffer_length, offset, message, length);
}

static const struct proc_ops proc_file_ops = {
    .proc_read = procfile_read,
};

static int __init lab4_init(void)
{
    int i;

    lab4_queue = alloc_workqueue(
        "lab4_queue", WQ_UNBOUND, MAX_ACTIVE);

    if (!lab4_queue)
        return -ENOMEM;

    proc_file = proc_create(
        "tsulab", 0444, NULL, &proc_file_ops);

    if (!proc_file) {
        destroy_workqueue(lab4_queue);
        return -ENOMEM;
    }

    for (i = 0; i < JOB_COUNT; i++) {
        jobs[i].id = i + 1;
        jobs[i].stages = 2 + (get_random_u32() % 3);
        jobs[i].delay_ms = 1000 + (get_random_u32() % 1000);
        jobs[i].current_stage = 0;
        jobs[i].status = 0;

        INIT_WORK(&jobs[i].work, work_handler);
        queue_work(lab4_queue, &jobs[i].work);
    }

    pr_info("lab4: queued %d works\n", JOB_COUNT);

    return 0;
}

static void __exit lab4_exit(void)
{
    proc_remove(proc_file);

    flush_workqueue(lab4_queue);

    pr_info("lab4: all works completed\n");

    destroy_workqueue(lab4_queue);

    pr_info("lab4: workqueue destroyed\n");
}

module_init(lab4_init);
module_exit(lab4_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Workqueue lab with proc status");
