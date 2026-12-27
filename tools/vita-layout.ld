/* vita-elf-create ajoute les métadonnées SCE au premier segment LOAD.
   Préserver l'alignement du segment de données et ménager une page libre. */
SECTIONS
{
    . = ALIGN(0x10000) + 0x10000;
}
INSERT BEFORE .init_array;
