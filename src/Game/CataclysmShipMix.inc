/* Retail soundevent uses two groups of 12 class rows, followed by other effects.
   Keep the ship groups separate from the HW1 tables, whose effect rows differ. */
enum { CATA_SHIP_AMBIENT_ROW = 12, CATA_CURVE_POINTS = 3, CATA_EQ_BANDS = 8 };

typedef struct CataShipMix
{
    int32_t range[2 * CATA_SHIP_AMBIENT_ROW][CATA_CURVE_POINTS];
    int32_t volume[2 * CATA_SHIP_AMBIENT_ROW][CATA_CURVE_POINTS];
    float frequency[CATA_CURVE_POINTS][CATA_EQ_BANDS];
} CataShipMix;

static int cataReadShipMixTable(const char *name, const char *tag, uint16_t columns,
                               uint16_t rows, void *table, size_t size)
{
    int length;
    uint16_t dimensions[2];
    const unsigned char *data = (const unsigned char *)hwCataDataView(name, &length);
    if (!data || length < 8 || memcmp(data, tag, 4) != 0)
        return 0;
    memcpy(dimensions, data + 4, sizeof(dimensions));
    if (dimensions[0] != columns || dimensions[1] < rows ||
        (size_t)(length - 8) != (size_t)dimensions[0] * dimensions[1] * 4 ||
        size > (size_t)(length - 8))
        return 0;
    memcpy(table, data + 8, size);
    return 1;
}

static int cataLoadShipMix(CataShipMix *mix)
{
    return cataReadShipMixTable("soundfx/range.lut", "RNG1", CATA_CURVE_POINTS,
                               2 * CATA_SHIP_AMBIENT_ROW, mix->range, sizeof(mix->range)) &&
           cataReadShipMixTable("soundfx/volume.lut", "VOL1", CATA_CURVE_POINTS,
                               2 * CATA_SHIP_AMBIENT_ROW, mix->volume, sizeof(mix->volume)) &&
           cataReadShipMixTable("soundfx/frequency.lut", "FRQ1", CATA_EQ_BANDS,
                               CATA_CURVE_POINTS, mix->frequency, sizeof(mix->frequency));
}

static int cataMixShipSound(const CataShipMix *mix, unsigned row, float distance,
                            float effectsVolume, float *eq)
{
    int point, band;
    float nearDistance, farDistance, nearVolume, fraction, volume;
    if (row >= 2 * CATA_SHIP_AMBIENT_ROW)
        return 0;
    for (point = 0; point < CATA_CURVE_POINTS; ++point)
    {
        farDistance = (float)mix->range[row][point];
        if (distance <= farDistance)
        {
            nearDistance = point ? (float)mix->range[row][point - 1] : 0.0f;
            nearVolume = point ? (float)mix->volume[row][point - 1] : 255.0f;
            fraction = farDistance > nearDistance ? (farDistance - distance) / (farDistance - nearDistance) : 0.0f;
            volume = effectsVolume * ((float)mix->volume[row][point] +
                     fraction * (nearVolume - (float)mix->volume[row][point]));
            if (volume < 10.0f) /* SFX_MIN_PERCEPTABLE_VOL from Cataclysm's SoundEvent.script. */
                return 0;
            for (band = 0; band < CATA_EQ_BANDS; ++band)
            {
                float farGain = mix->frequency[point][band];
                float nearGain = point ? mix->frequency[point - 1][band] : 1.0f;
                eq[band] = farGain + fraction * (nearGain - farGain);
            }
            return volume > 255.0f ? 255 : (int)(volume + 0.5f);
        }
    }
    return 0;
}
