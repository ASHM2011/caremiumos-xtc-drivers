// SPDX-License-Identifier: GPL-2.0
/*
 * XTC message hub (clean-room implementation)
 *
 * Matches the ND01 vendor interface:
 *   /sys/kernel/xtc_msg_hub/msg_hub
 *   /sys/kernel/xtc_msg_hub/msg_switch
 *
 * Protocol reversed from the ND01 kernel:
 *   - Netlink protocol 23 (custom XTC channel)
 *   - user-space daemon sends any message; driver records sender nlmsg_pid
 *     and replies with the 4-byte payload "ack"
 *   - /sys/kernel/xtc_msg_hub/msg_hub reads the daemon online state
 *     (-1 initially, 1 after the daemon handshake)
 *   - writing a 0x124-byte binary message (int type, module[16],
 *     submodule[16], payload[256]) forwards it to the daemon over netlink
 *   - msg_switch reads "msg hub switch state: %d\n" (0 enabled, 1 off);
 *     writing "off"/"on" toggles forwarding
 *
 * The vendor bbk_softdog reboot logic is intentionally omitted: it reboots
 * the watch when SystemServer has not performed the handshake and is unsafe
 * outside the original vendor userspace.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/netlink.h>
#include <net/netlink.h>
#include <linux/skbuff.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <net/net_namespace.h>
#include "xtc_compat.h"

#define XTC_NETLINK_PROTO	23
#define XTC_MSG_LEN		0x124

struct xtc_msg {
	int type;
	char module[16];
	char submodule[16];
	char payload[256];
} __packed;

static struct kobject *xtc_msg_hub_kobj;
static struct sock *xtc_nl_sk;
static DEFINE_MUTEX(xtc_msg_lock);
static int xtc_target_pid;
static int xtc_daemon_online = -1;
static int xtc_msg_disabled;

static void xtc_msg_send_ack(int pid)
{
	struct sk_buff *skb;
	struct nlmsghdr *nlh;

	skb = nlmsg_new(4, GFP_ATOMIC);
	if (!skb)
		return;
	nlh = nlmsg_put(skb, 0, 0, 0, 4, 0);
	if (!nlh) {
		kfree_skb(skb);
		return;
	}
	if (pid <= 0) {
		kfree_skb(skb);
		return;
	}
	memcpy(nlmsg_data(nlh), "ack", 4);
	netlink_unicast(xtc_nl_sk, skb, pid, MSG_DONTWAIT);
}

static void xtc_msg_hub_input(struct sk_buff *skb)
{
	struct nlmsghdr *nlh = nlmsg_hdr(skb);
	char buf[101];
	size_t len;
	int pid;

	if (!nlh || nlh->nlmsg_len < NLMSG_HDRLEN)
		return;

	len = nlh->nlmsg_len - NLMSG_HDRLEN;
	if (len > 100)
		len = 100;
	memset(buf, 0, sizeof(buf));
	memcpy(buf, nlmsg_data(nlh), len);
	pid = nlh->nlmsg_pid;
	if (pid <= 0)
		pid = NETLINK_CB(skb).portid;
	if (pid <= 0)
		return;

	pr_info("xtc_msg_hub receive message (pid:%d):%s\n", pid, buf);
	mutex_lock(&xtc_msg_lock);
	xtc_target_pid = pid;
	xtc_daemon_online = 1;
	mutex_unlock(&xtc_msg_lock);

	if (xtc_nl_sk)
		xtc_msg_send_ack(pid);
}

static int xtc_send_msg(struct xtc_msg *msg)
{
	struct nlmsghdr *nlh;
	struct sk_buff *skb;
	int pid, ret;

	mutex_lock(&xtc_msg_lock);
	if (xtc_msg_disabled) {
		mutex_unlock(&xtc_msg_lock);
		return -3;
	}
	pid = xtc_target_pid;
	if (xtc_daemon_online != 1 || pid <= 0) {
		mutex_unlock(&xtc_msg_lock);
		pr_debug("xtc_msg_hub daemon is not alive\n");
		return -10;
	}
	if (!xtc_nl_sk) {
		mutex_unlock(&xtc_msg_lock);
		return -ENODEV;
	}

	skb = nlmsg_new(sizeof(*msg), GFP_ATOMIC);
	if (!skb) {
		mutex_unlock(&xtc_msg_lock);
		return -ENOMEM;
	}
	nlh = nlmsg_put(skb, 0, 0, 0, sizeof(*msg), 0);
	if (!nlh) {
		kfree_skb(skb);
		mutex_unlock(&xtc_msg_lock);
		return -ENOMEM;
	}
	memcpy(nlmsg_data(nlh), msg, sizeof(*msg));
	ret = netlink_unicast(xtc_nl_sk, skb, pid, MSG_DONTWAIT);
	mutex_unlock(&xtc_msg_lock);
	return ret < 0 ? ret : 0;
}

static ssize_t xtc_msg_hub_show(struct kobject *kobj,
				struct kobj_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n",
			 READ_ONCE(xtc_daemon_online));
}

static ssize_t xtc_msg_hub_store(struct kobject *kobj,
				 struct kobj_attribute *attr,
				 const char *buf, size_t count)
{
	struct xtc_msg msg;

	if (count == 0)
		return -EINVAL;
	if (count < sizeof(msg)) {
		pr_debug("xtc_msg_hub: short message (%zu bytes)\n", count);
		return -EINVAL;
	}
	memset(&msg, 0, sizeof(msg));
	memcpy(&msg, buf, sizeof(msg));
	if (msg.type <= 0 || !msg.module[0] ||
	    !msg.submodule[0] || !msg.payload[0]) {
		pr_debug("xtc_msg_hub: malformed message\n");
		return -EINVAL;
	}
	xtc_send_msg(&msg);
	return count;
}

static ssize_t xtc_msg_switch_show(struct kobject *kobj,
				   struct kobj_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "msg hub switch state: %d\n",
			 READ_ONCE(xtc_msg_disabled));
}

static ssize_t xtc_msg_switch_store(struct kobject *kobj,
				    struct kobj_attribute *attr,
				    const char *buf, size_t count)
{
	char tmp[256];

	if (count == 0)
		return -EINVAL;
	memset(tmp, 0, sizeof(tmp));
	if (count >= sizeof(tmp))
		return -EINVAL;
	memcpy(tmp, buf, count);
	if (!strncmp(tmp, "off", 3)) {
		WRITE_ONCE(xtc_msg_disabled, 1);
	} else if (!strncmp(tmp, "on", 2)) {
		WRITE_ONCE(xtc_msg_disabled, 0);
	} else {
		pr_debug("xtc_msg_hub: invalid switch value '%s'\n", tmp);
	}
	pr_info("hello xtc_msg_switch = %d !\n", READ_ONCE(xtc_msg_disabled));
	return count;
}

static struct kobj_attribute xtc_msg_hub_attr =
	__ATTR(msg_hub, 0644, xtc_msg_hub_show, xtc_msg_hub_store);
static struct kobj_attribute xtc_msg_switch_attr =
	__ATTR(msg_switch, 0644, xtc_msg_switch_show, xtc_msg_switch_store);

static struct attribute *xtc_msg_hub_attrs[] = {
	&xtc_msg_hub_attr.attr,
	&xtc_msg_switch_attr.attr,
	NULL,
};

static const struct attribute_group xtc_msg_hub_group = {
	.attrs = xtc_msg_hub_attrs,
};

static int __init xtc_msg_hub_init(void)
{
	struct netlink_kernel_cfg cfg = {
		.input = xtc_msg_hub_input,
	};
	int ret;

	xtc_msg_hub_kobj = kobject_create_and_add("xtc_msg_hub", kernel_kobj);
	pr_info("xtc_msg_hub_init init now!\n");
	if (!xtc_msg_hub_kobj) {
		pr_err("failed to create xtc_msg_hub kobject\n");
		return -ENOMEM;
	}
	ret = sysfs_create_group(xtc_msg_hub_kobj, &xtc_msg_hub_group);
	if (ret) {
		pr_err("failed to create xtc_msg_hub sysfs group\n");
		kobject_put(xtc_msg_hub_kobj);
		xtc_msg_hub_kobj = NULL;
		return ret;
	}
	xtc_nl_sk = netlink_kernel_create(&init_net, XTC_NETLINK_PROTO, &cfg);
	if (!xtc_nl_sk)
		pr_err("error creating xtc_msg_hub netlink socket\n");
	return 0;
}

static void __exit xtc_msg_hub_exit(void)
{
	if (xtc_nl_sk) {
		netlink_kernel_release(xtc_nl_sk);
		xtc_nl_sk = NULL;
	}
	if (xtc_msg_hub_kobj) {
		sysfs_remove_group(xtc_msg_hub_kobj, &xtc_msg_hub_group);
		kobject_put(xtc_msg_hub_kobj);
		xtc_msg_hub_kobj = NULL;
	}
}

module_init(xtc_msg_hub_init);
module_exit(xtc_msg_hub_exit);

MODULE_DESCRIPTION("XTC message hub sysfs/netlink driver");
MODULE_LICENSE("GPL");
MODULE_VERSION("1.0.0");
