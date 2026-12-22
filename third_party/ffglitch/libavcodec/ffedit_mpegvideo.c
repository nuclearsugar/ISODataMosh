/* Modified by the ISO DataMosh project for release 1.54.61.
 * Integrated on 2026-12-22 from FFglitch 0.10.2.
 * Allowed the host to supply a reusable JSON context for frame export.
 */


/* This file is included by:
 * - ffedit_mpeg12.c
 * - ffedit_h263.c
 */

//---------------------------------------------------------------------
static void
ffe_mpegvideo_jctx_init(MpegEncContext *s)
{
    /* set jctx */
    if ( s->avctx->ffedit_export != 0 )
    {
        /* create one jctx for each exported frame */
        AVFrame *f = s->current_picture_ptr->f;
        f->jctx = s->avctx->iso_acquire_json
            ? s->avctx->iso_acquire_json(s->avctx->iso_json_opaque, 1)
            : json_ctx_new(1);
        s->jctx = f->jctx;
    }
    if ( s->jctx != NULL )
    {
        for ( size_t i = 0; i < MAX_THREADS; i++ )
            if ( s->thread_context[i] != NULL )
                s->thread_context[i]->jctx = json_ctx_start_thread(s->jctx, 1, i);
    }
}
