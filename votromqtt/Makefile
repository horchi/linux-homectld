# Makefile - votromqtt, Votronic to MQTT
#
# built / installed by the main Makefile with 'VOTROMQTT = 1' in Make.user (see ../Make.module)
#

MODTARGET = votromqtt
MODOBJS   = votro.o

include ../Make.module

# template unit for additional devices, one instance per device (votromqtt@<name>)

install-systemd: install-template

.PHONY: install-template

install-template:
	@$(call installUnit,votromqtt@.service,votromqtt@.service)

uninstall: uninstall-template

.PHONY: uninstall-template

uninstall-template:
	rm -f $(SYSTEMDDEST)/votromqtt@.service
