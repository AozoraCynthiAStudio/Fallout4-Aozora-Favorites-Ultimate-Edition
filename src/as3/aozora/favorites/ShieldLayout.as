package aozora.favorites
{
    import flash.display.*;
    import flash.text.*;
    import flash.utils.Dictionary;

    // A row renderer owns placement. Never patch entryList, FavoritesList or a sort key.
    public final class ShieldLayout
    {
        private static const FLAG:String = "aozoraShield27";
        private var attached:Dictionary = new Dictionary(true);
        private var failures:Dictionary = new Dictionary(true);
        private var liveEntries:Array;
        private var tick:uint = 0;
        public var nativeSlots:int;
        public var rejected:int;
        public var inlineCount:int;
        public var front:int;
        public var lastError:String = "-";

        public function begin(entries:Array):void
        {
            liveEntries = entries;
            ++tick;
            nativeSlots = inlineCount = front = rejected = 0;
        }

        private function glyph(slot:uint):String
        {
            return slot < 12 ? "1234567890-=".charAt(slot) : "*";
        }

        public function shield(slot:uint, height:Number,limit:Number=24):MovieClip
        {
            var clip:MovieClip = new MovieClip();
            clip.name = FLAG;
            clip.mouseEnabled = clip.mouseChildren = false;
            var tf:TextField = new TextField();
            tf.mouseEnabled = tf.selectable = false;
            tf.autoSize = TextFieldAutoSize.LEFT;
            tf.embedFonts = true;
            tf.defaultTextFormat = new TextFormat("AozoraShield",Math.max(14,Math.min(limit,height)),0xffffff);
            tf.text = glyph(slot);
            tf.x = -tf.width/2;
            tf.y = -tf.height/2;
            clip.addChild(tf);
            return clip;
        }

        // The host may tag or format its argument. Pass a fresh top-level object
        // even for cleanup. Never set favorite on the actual inventory object.
        private function snapshot(entry:Object):Object
        {
            var copy:Object = {};
            for (var k:String in entry) copy[k] = entry[k];
            if (!("text" in copy) || copy.text !== entry.text || copy.formID != entry.formID ||
                copy.nodeID != entry.nodeID) return null;
            return copy;
        }

        private function redraw(view:Object, entry:Object, option:String, mode:String):Boolean
        {
            var copy:Object = snapshot(entry);
            if (!copy) return false;
            if (mode == "slot") copy.favorite = 1;
            view.SetEntryText(copy,option);
            return true;
        }

        // Leave visible and favorite under host control. A reused row can change both.
        // The vanilla slot contains our own shield, so never fade that container.
        private function maskHeart(view:Object,s:Object):void
        {
            if (s.mode == "slot" || !("FavIcon_mc" in view)) return;
            var heart:DisplayObject = view.FavIcon_mc as DisplayObject;
            if (s.heart && s.heart !== heart) restoreHeart(s);
            if (!heart || !heart.visible || heart.alpha == 0) return;
            s.heart = heart;
            s.heartAlpha = heart.alpha;
            heart.alpha = 0;
        }

        private function restoreHeart(s:Object):void
        {
            if (s.heart && s.heart.alpha == 0) s.heart.alpha = s.heartAlpha;
            s.heart = null;
        }

        private function detach(view:Object, repaint:Boolean):void
        {
            var state:Object = attached[view];
            if (!state) return;
            delete attached[view];
            restoreHeart(state);
            var icon:MovieClip = state.icon;
            if (icon.parent) icon.parent.removeChild(icon);
            if (state.mode == "title") {
                // Restore only dimensions still owned by us, never a new layout from FallUI.
                var tf:TextField = state.anchor;
                if (tf.x == state.appliedX) tf.x = state.left;
                if (tf.width == state.appliedW) tf.width = state.width;
                if (state.vanilla && "appliedX" in state && tf === view.textField) alignVanilla(view,tf);
                return;
            }
            if (state.hidden) {
                for each (var child:DisplayObject in state.hidden) child.visible = true;
                var current:int = int(view.itemIndex);
                if (liveEntries === state.entries && current == state.index && state.entries[current] === state.entry)
                    state.anchor.visible = Boolean(state.entry.favorite);
                else if (state.forced && liveEntries && current >= 0 && current < liveEntries.length &&
                    liveEntries[current] && "favorite" in liveEntries[current])
                    state.anchor.visible = Boolean(liveEntries[current].favorite);
            }
            if (repaint && state.redrawn && liveEntries === state.entries && view.stage && view.visible && int(view.itemIndex) == state.index &&
                state.entries[state.index] === state.entry) {
                try { redraw(view,state.entry,state.option,"clear"); }
                catch (err:Error) { lastError = "clear-" + err.errorID; }
            }
        }

        public function finish(clear:Boolean=false):void
        {
            for (var v:Object in attached) {
                if (clear || attached[v].tick != tick) detach(v,true);
            }
        }

        public function dirty():Boolean
        {
            for (var v:Object in attached) {
                var s:Object = attached[v];
                if (s.mode != "slot" && "FavIcon_mc" in v && v.FavIcon_mc &&
                    v.FavIcon_mc.visible && v.FavIcon_mc.alpha > 0) return true;
                if (!v.stage || !v.visible || int(v.itemIndex) != s.index ||
                    s.entries[s.index] !== s.entry || !s.icon.visible || !s.anchor.visible ||
                    s.selected != Boolean(v.selected) || (s.mode == "title" &&
                    (s.anchor.x != s.appliedX || s.anchor.width != s.appliedW))) return true;
            }
            return false;
        }

        private function mount(view:Object,s:Object):void
        {
            var fav:MovieClip = view.FavIcon_mc as MovieClip;
            // Last resort only. Preserve the heart container and its host positioning.
            s.mode = "slot";
            s.anchor = fav;
            s.hidden = [];
            for (var j:int=0; j<fav.numChildren; ++j) {
                var child:DisplayObject = fav.getChildAt(j);
                if (child.visible) {
                    s.hidden.push(child);
                    child.visible = false;
                }
            }
            fav.addChild(s.icon);
        }

        // Vanilla positions visible trailing icons from the rendered line end.
        // The equip icon and FallUI's independent columns must stay where the host put them.
        private function alignVanilla(view:Object,tf:TextField):void
        {
            if (!tf.text.length || !tf.parent) return;
            var star:DisplayObject = "LegendaryIcon_mc" in view ? view.LegendaryIcon_mc as DisplayObject : null;
            var search:DisplayObject = "SearchIcon_mc" in view ? view.SearchIcon_mc as DisplayObject : null;
            if ((!star || !star.visible) && (!search || !search.visible)) return;
            var end:Number = tf.x + Math.min(tf.textWidth,tf.width) + 15;
            if (star && star.visible && star.parent === tf.parent) {
                star.x = end;
                end += star.width/2 + 10;
            }
            if (search && search.visible && search.parent === tf.parent) search.x = end;
        }

        private function placeTitle(view:Object,s:Object):Boolean
        {
            var tf:TextField = s.anchor;
            if (!tf || !tf.parent || !tf.visible || !tf.text.length || tf.width < 32) return false;
            var icon:MovieClip = s.icon;
            var inset:Number = Math.ceil(icon.width + 2);
            if (tf.x != s.appliedX) s.left = tf.x;
            if (tf.width != s.appliedW) s.width = tf.width;
            if (s.width < inset + 12) return false;
            if (icon.parent !== tf.parent) tf.parent.addChild(icon);
            if (tf.width != s.appliedW) tf.width = s.width - inset;
            if (tf.x != s.appliedX) tf.x = s.left + inset;
            s.appliedX = tf.x;
            s.appliedW = tf.width;
            icon.x = s.left + icon.width/2;
            icon.y = tf.y + tf.height/2;
            icon.visible = true;
            var ink:uint = view.selected ? 0 : tf.textColor;
            var label:TextField = icon.getChildAt(0) as TextField;
            if (label.textColor != ink) label.textColor = ink;
            s.tick = tick;
            s.selected = Boolean(view.selected);
            maskHeart(view,s);
            if (s.vanilla) alignVanilla(view,tf);
            ++front;
            ++inlineCount;
            return true;
        }

        private function tryFront(view:Object,entries:Array,index:int,entry:Object,slot:uint,vanilla:Boolean):Boolean
        {
            try {
                var tf:TextField = "textField" in view ? view.textField as TextField : null;
                if (!tf) return false;
                var size:Number = vanilla && tf.defaultTextFormat ? Number(tf.defaultTextFormat.size) : 0;
                if (vanilla && (!isFinite(size) || size < 12)) size = tf.height*0.7;
                var s:Object = {mode:"title",vanilla:vanilla,index:index,entries:entries,entry:entry,slot:slot,
                    node:entry.nodeID,form:entry.formID,anchor:tf,icon:vanilla ? shield(slot,Math.min(size,tf.height*0.8),30) : shield(slot,tf.height*0.8)};
                attached[view] = s;
                if (placeTitle(view,s)) return true;
            } catch (err:Error) { lastError = "title-" + err.errorID; }
            detach(view,false);
            return false;
        }

        public function show(view:Object,entries:Array,index:int,entry:Object,slot:uint,option:String,fallList:Boolean=false):Boolean
        {
            var s:Object = attached[view];
            var selected:Boolean = Boolean(view.selected);
            if (s && (s.entry !== entry || s.index != index || s.entries !== entries ||
                s.slot != slot || s.node != entry.nodeID || s.form != entry.formID)) {
                detach(view,false);
                s = null;
            }
            if (s && s.mode == "slot" && "textField" in view && view.textField &&
                view.textField.visible && view.textField.text.length && view.textField.width >= 48) {
                detach(view,true);
                s = null;
            }
            if (s && s.mode == "title") {
                if (s.anchor === view.textField && placeTitle(view,s)) return true;
                detach(view,false);
                s = null;
            }
            // Both UIs use a leading shield. Only size and trailing icon handling differ.
            var vanilla:Boolean = !fallList && !("mod" in view && view.mod);
            if (!s && tryFront(view,entries,index,entry,slot,vanilla)) return true;
            if (!s && failures[view] === entry) { ++rejected; return false; }
            try {
                var initial:Boolean = !s;
                if (initial) {
                    var fav:MovieClip = view.FavIcon_mc as MovieClip;
                    if (!fav || !fav.parent) throw new Error("anchor",2401);
                    s = {index:index,entries:entries,entry:entry,slot:slot,option:option,
                        node:entry.nodeID,form:entry.formID,icon:shield(slot,fav.height*1.4)};
                    attached[view] = s;
                    mount(view,s);
                }
                if (initial || !s.icon.visible || !s.anchor.visible || selected != s.selected) {
                    // Already-visible native hearts need no re-render. Otherwise ask the
                    // host to place its slot using a disposable copy, never the real entry.
                    if (!s.anchor.visible || s.redrawn) {
                        if ("SetEntryText" in view && view.SetEntryText is Function &&
                            redraw(view,entry,option,s.mode)) {
                            s.redrawn = true;
                        } else {
                            // Non-enumerable rows cannot be re-rendered safely. Reuse the
                            // host's existing anchor without modifying its entry or title.
                            s.anchor.visible = true;
                            s.forced = true;
                        }
                    }
                    if (!s.icon.visible || !s.anchor.visible) throw new Error("layout",2303);
                }
                s.tick = tick;
                s.selected = selected;
                maskHeart(view,s);
                ++nativeSlots;
                return true;
            } catch (err:Error) {
                lastError = "draw-" + err.errorID;
                failures[view] = entry;
                detach(view,true);
                ++rejected;
            }
            return false;
        }
    }
}
