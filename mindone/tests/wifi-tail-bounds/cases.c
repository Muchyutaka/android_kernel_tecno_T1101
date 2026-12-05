// SPDX-License-Identifier: GPL-2.0
// SPDX-FileCopyrightText: 2026 The LineageOS Project
int main(int argc, char **argv)
{
    assert(argc == 2);
    assert(!strcmp(argv[1], "tx"));
    unsigned counts[] = {1, 2, 3, 14, 64, 255};
    for (unsigned i = 0; i < sizeof(counts) / sizeof(counts[0]); i++)
        tx(counts[i]);
    printf("6 channel table scenarios passed; tail offset=%zu\n", offsetof(struct TX_PWR_CTRL_ELEMENT, rChlSettingList));
    return 0;
}
