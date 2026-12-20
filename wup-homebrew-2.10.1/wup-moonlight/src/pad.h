/* pad.c: finding computers running Sunshine on the network (mDNS) */
#pragma once
int pad_discover(char found[][64], int max, int ms);   /* their addresses: how many */
