package aozora.favorites
{
    import flash.display.*;
    import flash.events.Event;
    import flash.text.*;
    import flash.geom.Point;
    import flash.utils.Dictionary;

    public class AozoraPipboyMarks extends Sprite
    {
        [Embed(source="AozoraShield.ttf",fontName="AozoraShield",mimeType="application/x-font",embedAsCFF="false")]
        private static const Shield:Class;
        private const decorated:Dictionary = new Dictionary(true);
        private const layout:ShieldLayout = new ShieldLayout();
        private var fallList:Boolean;
        private var seen:Dictionary;
        private var hit:Object;
        private var owner:Object;
        private var matched:int;
        private var ready:Boolean;
        private var pageScan:Boolean;
        private var entries:Array;
        private var fields:int;
        private var titles:int;
        private var links:int;
        private var sample:String;
        private var traces:int;
        private var embedded:int;
        private var lateSeen:Boolean;
        private var pending:Array;
        private var overlays:int;
        private var dark:int;
        private var lateFixes:int;
        private var host:Object;
        private var source:Array;
        private var lookup:Object = {};
        private var nodes:Object = {};

        public function AozoraPipboyMarks()
        {
            mouseEnabled = mouseChildren = false;
            try { Font.registerFont(Shield); ready = true; }
            catch (err:Error) { ready = false; }
            addEventListener(Event.ENTER_FRAME, refresh, false, -1000);
            addEventListener(Event.EXIT_FRAME, checkLate, false, -1000);
            addEventListener(Event.RENDER, checkLate, false, -1000);
            addEventListener(Event.REMOVED_FROM_STAGE, clearAll);
        }

        private function restore(field:TextField):void
        {
            var icon:MovieClip = decorated[field].icon;
            if (icon.parent) icon.parent.removeChild(icon);
            delete decorated[field];
        }

        private function clearAll(e:Event=null):void
        {
            layout.finish(true);
            for (var f:Object in decorated) restore(f as TextField);
        }

        // A host renderer may rewrite a selected row after ENTER_FRAME.
        // Revalidate against live row identity before updating an independent badge.
        private function checkLate(e:Event):void
        {
            lateSeen = true;
            if (!stage || !matched || !host || !host.parent || !host.parent.visible) return;
            try {
                if (layout.dirty()) { refresh(e); return; }
                for (var f:Object in decorated) {
                    var field:TextField = f as TextField;
                    if (!field.stage || !field.visible || field.text !== decorated[field].text) {
                        ++lateFixes;
                        refresh(e);
                        return;
                    }
                    positionBadge(field,decorated[field]);
                }
            } catch (err:Error) {
                host.aozoraStatus = "shield32 lateError=" + err.errorID;
            }
        }

        // Fusion can invert an entire row without changing the label's textColor.
        // Resolve the current inventory node again at render time, even after sorting.
        private function selectedMarker(match:Object):Boolean
        {
            if (!owner || !uint(match.node)) return false;
            var current:Object = "selectedEntry" in owner ? owner.selectedEntry : null;
            if (!current && entries && "selectedIndex" in owner && owner.selectedIndex != null) {
                var index:int = int(owner.selectedIndex);
                if (index >= 0 && index < entries.length) current = entries[index];
            }
            return current != null && "nodeID" in current && uint(current.nodeID) == uint(match.node) &&
                (!("formID" in current) || uint(current.formID) == uint(match.form));
        }

        // Share the Fusion name layer, including its draw order, clipping and Pip-Boy tint.
        // Never add RGB offsets: they bypass the inherited phosphor colour.
        private function positionBadge(field:TextField,state:Object):void
        {
            var icon:MovieClip = state.icon;
            var layer:DisplayObjectContainer = field.parent;
            if (!layer) return;
            if (icon.parent !== layer) layer.addChild(icon);
            var line:TextLineMetrics = field.getLineMetrics(0);
            var p:Point = layer.globalToLocal(field.localToGlobal(new Point(
                line.x + line.width + 4, 2 + line.height/2)));
            icon.x = p.x + icon.width/2;
            icon.y = p.y;
            var label:TextField = icon.getChildAt(0) as TextField;
            var style:TextFormat = field.getTextFormat(0,1);
            var ink:uint = style && style.color != null ? uint(style.color) & 0xffffff : field.textColor;
            var row:Object = state.view;
            var focused:Boolean = (row && "selected" in row && Boolean(row.selected)) || selectedMarker(state.match);
            if (focused) ink = 0;
            if (state.ink !== ink || label.textColor != ink) {
                var format:TextFormat = label.defaultTextFormat;
                format.color = ink;
                label.defaultTextFormat = format;
                label.setTextFormat(format);
                state.ink = ink;
            }
        }

        private function markerKey(match:Object):String
        {
            return "#" + match.form + ":" + match.node + ":" + match.qty + ":" + match.label;
        }

        // Resolve the visible labels first regardless of display-list order.
        // Calling SetEntryText on the backing row can restart the host's layout.
        private function drawPending():void
        {
            for each (var job:Object in pending) {
                var key:String = markerKey(job.linked);
                if (hit[key]) {
                    if (hit[key] !== true) hit[key].view = job.view;
                    continue;
                }
                var view:Object = job.view;
                var tf:TextField = "textField" in view ? view.textField as TextField : null;
                if (fields && !fallList && (!tf || !tf.visible || !tf.alpha || !tf.text.length)) continue;
                if (ready && layout.show(view,entries,job.index,job.entry,uint(job.linked.slot),
                    owner && "textOption" in owner ? owner.textOption : "text",fallList)) {
                    hit[key] = true;
                    ++matched;
                } else if (!sample) sample = "row=" + job.index + " failure=" + layout.lastError;
            }
            pending = null;
        }

        private function refresh(e:Event):void
        {
            if (!parent || !parent.parent || !stage) return;
            host = parent.parent;
            try {
                var rows:Array = host.aozoraRows as Array;
                if (rows !== source) {
                    source = rows;
                    lookup = {};
                    nodes = {};
                    if (rows) for each (var row:Object in rows) {
                        if (uint(row.node)) nodes["n"+row.node] = row;
                        var k:String = "#" + uint(row.qty) + "|" + displayName(row.label);
                        lookup[k] = !row.unique || lookup.hasOwnProperty(k) ? null : row;
                    }

                }
                var page:Object = host.parent;
                if (!rows || !rows.length || !page || !page.visible) {
                    clearAll();
                    host.aozoraStatus = "shield32 idle";
                    return;
                }
                owner = host.aozoraList;
                // Resolve the live list every refresh, including opens before selection exists.
                var rootMenu:Object = host.aozoraRoot;
                var current:Object = rootMenu && "CurrentPage" in rootMenu ? rootMenu.CurrentPage : null;
                if (current && "List_mc" in current && current.List_mc is DisplayObjectContainer &&
                    current.List_mc.visible) owner = current.List_mc;
                var rootBox:DisplayObjectContainer = page as DisplayObjectContainer;
                var list:DisplayObjectContainer = owner as DisplayObjectContainer;
                if (!list || !list.stage || !list.visible || list.alpha == 0) list = rootBox;

                seen = new Dictionary(true);
                hit = {};
                pending = [];
                overlays = 0;
                matched = embedded = fields = titles = links = 0;
                sample = "";
                entries = owner && "entryList" in owner ? owner.entryList as Array : null;
                if (!entries && owner && "EntriesA" in owner) entries = owner.EntriesA as Array;
                pageScan = list == rootBox;
                fallList = owner && "mod" in owner && Boolean(owner.mod);
                layout.begin(entries);
                if (list) walk(list,0,null,-1);
                drawPending();
                layout.finish();
                dark = 0;
                var darkSlot:String = "-";
                for (var f:Object in decorated) {
                    if (!seen[f]) restore(f as TextField);
                    else {
                        positionBadge(f as TextField,decorated[f]);
                        if (decorated[f].ink === 0) { ++dark; darkSlot = String(uint(decorated[f].slot)+1); }
                    }
                }
                if (!matched && sample && traces < 6 && host.aozoraTraceFocus is Function) {
                    host.aozoraTraceFocus("shield32 " + sample);
                    ++traces;
                }
                host.aozoraStatus = "shield32 registered=" + ready + " marked=" + matched + " embeddedFields=" + embedded +
                    " fall=" + fallList + " entries=" + (entries ? entries.length : 0) +
                    " fields=" + fields + " titles=" + titles + " linkedTitles=" + links +
                    " slot=" + layout.nativeSlots + " front=" + layout.front + " titleShield=" + layout.inlineCount + " rejected=" + layout.rejected +
                    " last=" + layout.lastError + " late=" + lateSeen + " lateRescans=" + lateFixes + " overlay=" + overlays + " dark=" + dark + " darkSlot=" + darkSlot;
            } catch (err:Error) {
                clearAll();
                host.aozoraStatus = "shield32 error=" + err.errorID;
            }
        }

        private function walk(box:DisplayObjectContainer, depth:int, entry:Object, rowIndex:int):void
        {
            if (box.name == "aozoraFusionBadge32" || depth > 12 || !box.visible || box.alpha == 0 || box == host) return;
            var view:Object = box;
            // FallUI sets itemIndex to the underlying entry index even after filtering.
            // Its main textField can have category tags, suffixes and count removed.
            if ("itemIndex" in view && isFinite(Number(view.itemIndex))) {
                rowIndex = int(view.itemIndex);
                entry = entries && rowIndex >= 0 && rowIndex < entries.length ? entries[rowIndex] : null;
            }
            if (!entry && "data" in view && view.data && typeof view.data == "object" && "formID" in view.data)
                entry = view.data;
            if ("itemIndex" in view && ("FavIcon_mc" in view || fallList)) {
                // Known inventory renderers never go through the title-prefix fallback.
                if (!entries || rowIndex < 0 || rowIndex >= entries.length || !entry ||
                    entries[rowIndex] !== entry || !("formID" in entry) || !("nodeID" in entry)) return;
                ++titles;
                var linked:Object = nodes["n"+uint(entry.nodeID)];
                if (!linked || uint(entry.formID) != uint(linked.form) ||
                    ("count" in entry && uint(entry.count) && uint(entry.count) != uint(linked.qty))) return;
                ++links;
                pending.push({view:view,index:rowIndex,entry:entry,linked:linked});
                return;
            }
            if (rowIndex >= 0 && "textField" in view && view.textField is TextField) {
                var title:TextField = view.textField as TextField;
                if (title.visible && title.alpha > 0 && box.contains(title) && title.text.length) {
                    ++titles;
                    consider(title,entry,rowIndex,true);
                    return;
                }
            }
            for (var i:int=0; i<box.numChildren; ++i) {
                var child:DisplayObject = box.getChildAt(i);
                if (!child.visible || child.alpha == 0) continue;
                if (child is TextField) consider(child as TextField,entry,rowIndex);
                else if (child is DisplayObjectContainer) walk(child as DisplayObjectContainer,depth+1,entry,rowIndex);
            }
        }

        private function displayName(value:String):String
        {
            return value.replace(/^\[[^\[\]\r\n]{1,64}\][ \t]+/,"");
        }

        private function consider(field:TextField, entry:Object, rowIndex:int, primary:Boolean=false):void
        {
            if (fallList || (pageScan && !entry && rowIndex < 0)) return;
            if (!field.text.length || field.type == TextFieldType.INPUT) return;
            ++fields;
            if (primary && entry && "nodeID" in entry && nodes["n"+uint(entry.nodeID)]) ++links;
            if (!sample && (primary || entry)) sample = "row=" + rowIndex + " node=" +
                (entry && "nodeID" in entry ? entry.nodeID : "-") + " field=" + field.name +
                " embed=" + field.embedFonts + " text=" + field.text.substr(0,64);
            var raw:String = field.text;
            var label:String = raw.replace(/^\s+|\s+$/g,"");
            label = displayName(label);
            var suffix:Array = /^(.*?)\s*\((\d+)\)$/.exec(label);
            var base:String = suffix ? String(suffix[1]) : label;
            var qty:uint = suffix ? uint(suffix[2]) : 1;
            var node:uint = entry && "nodeID" in entry ? uint(entry.nodeID) : 0;
            var count:uint = entry && "count" in entry && uint(entry.count) ? uint(entry.count) : qty;
            var match:Object = node ? nodes["n"+node] : null;
            var byNode:Boolean = match != null;
            if (!match) {
                match = lookup["#" + count + "|" + label];
                if (!match && suffix && count == qty) match = lookup["#" + qty + "|" + base];
            }
            if (!match || (entry && "formID" in entry && uint(entry.formID) != uint(match.form))) return;
            // A verified row title can be localized, shortened or split into columns.
            // Generic fields still need an exact displayed name and quantity.
            var identified:Boolean = primary && byNode && entry && "formID" in entry &&
                uint(entry.formID) == uint(match.form) && (!("count" in entry) || !uint(entry.count) ||
                uint(entry.count) == uint(match.qty));
            var expected:String = displayName(match.label);
            if (!identified && label != expected && (!suffix || base != expected || qty != uint(match.qty))) return;
            if (!byNode && (!match.unique || (node && uint(match.node)))) return;
            var key:String = markerKey(match);
            if (!ready || hit[key]) return;
            hit[key] = true;
            var slot:uint = uint(match.slot);
            var state:Object = decorated[field];
            if (state && (state.slot != slot || state.height != field.height)) {
                restore(field);
                state = null;
            }
            if (!state) {
                state = {icon:layout.shield(slot,field.height*0.8),slot:slot,height:field.height};
                decorated[field] = state;
                state.icon.name = "aozoraFusionBadge32";
            }
            state.text = field.text;
            state.match = match;
            state.view = null;
            hit[key] = state;
            seen[field] = true;
            ++overlays;
            if (field.embedFonts) ++embedded;
            ++matched;
        }
    }
}
