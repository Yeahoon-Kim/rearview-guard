obj-m += rccam.o
KDIR ?= /root/v6l/x/usr/src/linux-headers-7.0.0-44-generic
all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules
clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
