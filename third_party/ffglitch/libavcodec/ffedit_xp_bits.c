/* Modified by the ISO DataMosh project for release 1.54.61.
 * Integrated on 2026-12-22 from FFglitch 0.10.2.
 * Added bitstream buffer reuse, capacity checks and allocation error handling.
 */

/*
 * Copyright (c) 2017-2024 Ramiro Polla
 *
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

#include "ffedit.h"
#include "ffedit_xp_bits.h"
#include "internal.h"
#include <limits.h>

/*-------------------------------------------------------------------*/
static const AVClass ffe_transplicate_bits_class = {
    .class_name = "FFEditTransplicateBits",
    .item_name  = av_default_item_name,
    .version    = LIBAVUTIL_VERSION_INT,
};

/*-------------------------------------------------------------------*/
int ffe_transplicate_bits_init(
        AVCodecContext *avctx,
        FFEditTransplicateBitsContext *xp,
        size_t pkt_size)
{
    if ( xp->pb != NULL && !xp->reusable_ready )
        return 0;

    if ( xp->reusable_ready && !avctx->iso_reuse_transplicate )
        ffe_transplicate_bits_free(xp);

    xp->av_class = &ffe_transplicate_bits_class;

    // allocate buffer at least 50% bigger than original packet size
    // and at least 3 MB.
    pkt_size = FFMAX(pkt_size, 0x200000);
    if (pkt_size > (size_t)INT_MAX * 2 / 3)
        return AVERROR(EINVAL);
    pkt_size += pkt_size >> 1;

    if ( xp->capacity < pkt_size )
    {
        /* Completed packet bytes live in separate owned output storage. A
         * larger writer starts empty, so preserve FFmpeg's allocation alignment
         * without copying any dead scratch bytes through av_realloc. */
        uint8_t *storage = av_malloc(pkt_size);
        if ( storage == NULL )
            return AVERROR(ENOMEM);
        av_free(xp->data);
        xp->data = storage;
        xp->capacity = pkt_size;
        avctx->iso_xp_grows++;
    }
    avctx->iso_xp_capacity = xp->capacity;

    if ( xp->pb == NULL ) xp->pb = av_malloc(sizeof(PutBitContext));
    if ( xp->pb == NULL )
    {
        av_freep(&xp->data);
        xp->capacity = 0;
        return AVERROR(ENOMEM);
    }

    init_put_bits(xp->pb, xp->data, xp->capacity);
    xp->reusable_ready = 0;

    return 0;
}

/*-------------------------------------------------------------------*/
void ffe_transplicate_bits_merge(
        AVCodecContext *avctx,
        FFEditTransplicateBitsContext *dst_xp,
        FFEditTransplicateBitsContext *src_xp)
{
    if ( dst_xp->pb != NULL && src_xp != NULL )
        ff_copy_bits(dst_xp->pb, src_xp->pb->buf, put_bits_count(src_xp->pb));
}

/*-------------------------------------------------------------------*/
void ffe_transplicate_bits_free(FFEditTransplicateBitsContext *xp)
{
    av_freep(&xp->pb);
    av_freep(&xp->data);
    xp->capacity = 0;
    xp->reusable_ready = 0;
}

/*-------------------------------------------------------------------*/
void ffe_transplicate_bits_flush(
        AVCodecContext *avctx,
        FFEditTransplicateBitsContext *xp,
        const AVPacket *pkt)
{
    FFEditTransplicatePacket *packet;
    size_t nb_ffe_xp_packets;
    size_t idx;
    int bitcount;
    int ret;

    if ( xp->pb == NULL )
        return;

    bitcount = put_bits_count(xp->pb);
    flush_put_bits(xp->pb);

    nb_ffe_xp_packets = avctx->nb_ffe_xp_packets;
    idx = nb_ffe_xp_packets++;

    /* The plugin releases payloads between frames but retains one descriptor.
     * Other FFglitch clients can still accumulate multiple emitted packets. */
    if ( !avctx->iso_reuse_transplicate || idx != 0 || avctx->ffe_xp_packets == NULL )
    {
        ret = av_reallocp_array(&avctx->ffe_xp_packets, nb_ffe_xp_packets, sizeof(FFEditTransplicatePacket));
        if ( ret < 0 )
            return;
    }

    avctx->nb_ffe_xp_packets = nb_ffe_xp_packets;

    packet = &avctx->ffe_xp_packets[idx];
    packet->i_pos = pkt->pos;
    packet->i_size = pkt->size;
    packet->o_size = (bitcount + 7) >> 3;
    packet->data = av_malloc(packet->o_size + AV_INPUT_BUFFER_PADDING_SIZE);
    if ( packet->data != NULL )
    {
        memcpy(packet->data, xp->data, packet->o_size);
        memset(packet->data + packet->o_size, 0, AV_INPUT_BUFFER_PADDING_SIZE);
    }

    /* Retained scratch never backs the published packet or Freeze All refs. */
    if ( avctx->iso_reuse_transplicate && xp->capacity <= 64u*1024u*1024u )
        xp->reusable_ready = 1;
    else
    {
        ffe_transplicate_bits_free(xp);
        avctx->iso_xp_capacity = 0;
    }
}

/*-------------------------------------------------------------------*/
PutBitContext *ffe_transplicate_bits_pb(FFEditTransplicateBitsContext *xp)
{
    return xp->reusable_ready ? NULL : xp->pb;
}

/*-------------------------------------------------------------------*/
PutBitContext *ffe_transplicate_bits_save(FFEditTransplicateBitsContext *xp)
{
    xp->saved = *(xp->pb);
    return &xp->saved;
}

/*-------------------------------------------------------------------*/
void ffe_transplicate_bits_restore(
        FFEditTransplicateBitsContext *xp,
        PutBitContext *saved)
{
    *(xp->pb) = *saved;
}
