#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

struct rva23_input {
    void __iomem *base;
    struct input_dev *dev;
};

static irqreturn_t rva23_input_irq(int irq, void *data)
{
    struct rva23_input *ri = data;
    int handled = 0;

    while (readl(ri->base + 0x00) & 1) {
        u32 type = readl(ri->base + 0x04);
        u32 code = readl(ri->base + 0x08);
        s32 val  = (s32)readl(ri->base + 0x0c);
        input_event(ri->dev, type, code, val);
        handled = 1;
    }
    return handled ? IRQ_HANDLED : IRQ_NONE;
}

static int rva23_input_probe(struct platform_device *pdev)
{
    struct rva23_input *ri;
    struct input_dev *idev;
    int irq, err, k;

    ri = devm_kzalloc(&pdev->dev, sizeof(*ri), GFP_KERNEL);
    if (!ri)
        return -ENOMEM;

    ri->base = devm_platform_ioremap_resource(pdev, 0);
    if (IS_ERR(ri->base))
        return PTR_ERR(ri->base);

    irq = platform_get_irq(pdev, 0);
    if (irq < 0)
        return irq;

    idev = devm_input_allocate_device(&pdev->dev);
    if (!idev)
        return -ENOMEM;

    idev->name = "RVA23 WebOS Input";
    idev->phys = "rva23/input0";
    idev->id.bustype = BUS_HOST;

    __set_bit(EV_KEY, idev->evbit);
    __set_bit(EV_ABS, idev->evbit);
    __set_bit(EV_SYN, idev->evbit);
    for (k = 1; k < 128; k++)
        __set_bit(k, idev->keybit);
    __set_bit(BTN_LEFT, idev->keybit);
    __set_bit(BTN_RIGHT, idev->keybit);

    input_set_abs_params(idev, ABS_X, 0, 639, 0, 0);
    input_set_abs_params(idev, ABS_Y, 0, 479, 0, 0);

    ri->dev = idev;
    err = devm_request_irq(&pdev->dev, irq, rva23_input_irq, 0, "rva23-input", ri);
    if (err)
        return err;

    return input_register_device(idev);
}

static const struct of_device_id rva23_input_of_match[] = {
    { .compatible = "rva23,input" },
    { }
};
MODULE_DEVICE_TABLE(of, rva23_input_of_match);

static struct platform_driver rva23_input_driver = {
    .probe = rva23_input_probe,
    .driver = {
        .name = "rva23-input",
        .of_match_table = rva23_input_of_match,
    },
};
module_platform_driver(rva23_input_driver);
MODULE_LICENSE("GPL");
