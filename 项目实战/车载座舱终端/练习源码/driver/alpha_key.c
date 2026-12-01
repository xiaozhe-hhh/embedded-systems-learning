#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/gpio/consumer.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/slab.h>

struct alpha_key
{
    struct device *dev;
    struct gpio_desc *gpio;
    u32 code;
};

static irqreturn_t alpha_key_irq_thread(int irq,void *data)
{
    struct alpha_key *key = data;
    int pressed = gpiod_get_value_cansleep(key->gpio);
    //成功后 dev_info将键码写进内核日志
    dev_info(key->dev,"KEY0 irq=%d code=%u pressed=%d at probe\n",irq,key->code,pressed);
    return IRQ_HANDLED;
}

static int alpha_key_probe(struct platform_device *pdev)//probe函数
{
    struct device *dev = &pdev->dev;//
    struct alpha_key *key;//

    int irq;    
    int ret;
    key = devm_kzalloc(dev, sizeof(*key), GFP_KERNEL);
    if (!key)
        return -ENOMEM;
    key->dev = dev;

    ret = of_property_read_u32(dev->of_node, "linux,code", &key->code);
    if (ret) {
        dev_err(dev, "cannot read linux,code: %d\n", ret);
        return ret;
    }

    key->gpio = devm_gpiod_get(dev, "key", GPIOD_IN);
    if (IS_ERR(key->gpio)) {
        ret = PTR_ERR(key->gpio);
        if (ret != -EPROBE_DEFER)
            dev_err(dev, "cannot request key GPIO: %d\n", ret);
        return ret;
    }

    irq = gpiod_to_irq(key->gpio);
    if (irq < 0) {
        dev_err(dev, "cannot map GPIO to IRQ: %d\n", irq);
        return irq;
    }

    ret = devm_request_threaded_irq(dev, irq, NULL, alpha_key_irq_thread,
                                    IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING |
                                    IRQF_ONESHOT, dev_name(dev), key);
    if (ret) {
        dev_err(dev, "cannot request IRQ %d: %d\n", irq, ret);
        return ret;
    }

    dev_info(dev, "KEY0 listening on irq=%d code=%u\n", irq, key->code);
    return 0;
}
static const struct of_device_id alpha_key_ids[]={
    { .compatible = "study,alpha-key"},
    { }
};
MODULE_DEVICE_TABLE(of,alpha_key_ids);

static struct platform_driver alpha_key_driver = {
    .probe = alpha_key_probe,
    .driver = {
        .name = "alpha_key",
        .of_match_table = alpha_key_ids,
    },
};
module_platform_driver(alpha_key_driver);

MODULE_LICENSE("GPL");