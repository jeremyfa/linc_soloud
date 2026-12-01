package soloud;

/**
 * A sound that plays the samples of a `Wav` and can loop on a part of them,
 * to the sample (see `linc_soloud.h`). The wav must outlive it.
 */
@:keep
@:native("::linc::soloud::RegionWav*")
@:include('linc_soloud.h')
extern class RegionWav extends AudioSource {

    inline static function create(wav:Wav):RegionWav {
        return untyped __cpp__('::linc::soloud::createRegionWav({0})', wav);
    }

    inline function destroy():Void {
        untyped __cpp__('::linc::soloud::destroyRegionWav({0})', this);
    }

}
