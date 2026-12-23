R"lua(
-- Defold source assets use protobuf text, including concatenated quoted
-- strings containing another complete message for embedded components.
local function parse(text)
    local i = 1
    local function skip()
        repeat
            i = text:match("^%s*()", i)
            if text:sub(i,i) ~= "#" then return end
            i = text:find("\n",i,true) or (#text+1)
        until false
    end
    local escapes = {n="\n", r="\r", t="\t", ['"']='"', ['\\']='\\'}
    local function quoted()
        local pieces = {}
        repeat
            i = i+1
            while true do
                local j = assert(text:find('["\\]',i), "unfinished string")
                pieces[#pieces+1] = text:sub(i,j-1)
                i = j+1
                if text:sub(j,j)=='"' then break end
                pieces[#pieces+1] = assert(escapes[text:sub(i,i)],"invalid escape")
                i = i+1
            end
            skip()
        until text:sub(i,i)~='"'
        return table.concat(pieces)
    end
    local function message(depth)
        assert(depth<32, "nested asset limit")
        local fields = {}
        while true do
            skip()
            if i>#text then assert(depth==0, "truncated asset") break end
            if text:sub(i,i)=="}" then assert(depth>0) i=i+1 break end
            local name, pos = text:match("^([%w_]+)()", i)
            i = assert(pos, "invalid asset field")
            skip()
            if text:sub(i,i)==":" then i=i+1 skip() end
            local value
            if text:sub(i,i)=="{" then
                i=i+1
                value=message(depth+1)
            elseif text:sub(i,i)=='"' then
                value=quoted()
            else
                value,pos=text:match("^([%w_%+%.%-]+)()",i)
                i=assert(pos, "invalid asset value")
                value=tonumber(value) or value
            end
            fields[name]=fields[name] or {}
            table.insert(fields[name],value)
        end
        return fields
    end
    return message(0)
end

local function one(t,k,d)
    if t and t[k] then return t[k][1] end
    return d
end
local cache={}
local function asset(path)
    assert(path,"missing asset reference")
    if not cache[path] then cache[path]=parse(read_asset(path)) end
    return cache[path]
end
local config,section={},''
for line in read_asset("game.project"):gmatch("[^\r\n]+") do
    section=line:match("^%s*%[([^%]]+)%]") or section
    local k,v=line:match("^%s*([%w_]+)%s*=%s*(.-)%s*$")
    if k then config[section.."."..k]=v end
end
local width,height=tonumber(config["display.width"] or 960),tonumber(config["display.height"] or 640)
viewport(width,height)
local scene=asset((assert(config["bootstrap.main_collection"],"main_collection missing"):gsub("collectionc$","collection")))
assert(not scene.collection_instances, "nested collections unsupported")
local bindings={}
local input=config["input.game_binding"]
if input and input~="" then
    local map=asset((input:gsub("bindingc$","binding")))
    for _,kind in ipairs({"key_trigger","mouse_trigger","touch_trigger"}) do
        for _,b in ipairs(map[kind] or {}) do
            local key=one(b,"input")
            bindings[key]=one(b,"action")
            bind(key,bindings[key])
        end
    end
end

local vector={}
local function vec(x,y,z,w)
    if type(x)=="table" then return setmetatable({x=x.x,y=x.y,z=x.z,w=x.w},vector) end
    return setmetatable({x=x or 0,y=y or x or 0,z=z or x or 0,w=w},vector)
end
function vector.__add(a,b) return vec(a.x+b.x,a.y+b.y,a.z+b.z) end
function vector.__sub(a,b) return vec(a.x-b.x,a.y-b.y,a.z-b.z) end
function vector.__unm(a) return vec(-a.x,-a.y,-a.z) end
function vector.__mul(a,b)
    if type(a)=="number" then a,b=b,a end
    return vec(a.x*b,a.y*b,a.z*b)
end
function vector.__div(a,b) return a*(1/b) end
local function dot(a,b) return a.x*b.x+a.y*b.y+a.z*b.z end
local function length(a) return math.sqrt(dot(a,a)) end
local function normalize(a) local n=length(a) return n>0 and a/n or vec() end
local function xyz(t,d) return vec(one(t,"x",d),one(t,"y",d),one(t,"z",d)) end
local function transform(node)
    local rot=one(node,"rotation")
    local scale=one(node,"scale3",one(node,"scale",1))
    if type(scale)=="table" then scale=xyz(scale,1) else scale=vec(scale) end
    assert(one(rot,"x",0)==0 and one(rot,"y",0)==0, "3D rotation unsupported")
    return {p=xyz(one(node,"position"),0),a=2*math.atan(one(rot,"z",0),one(rot,"w",1)),s=scale}
end
local function offset(t,p)
    local c,s=math.cos(t.a),math.sin(t.a)
    return vec(c*t.s.x*p.x-s*t.s.y*p.y,s*t.s.x*p.x+c*t.s.y*p.y,t.s.z*p.z)
end
local function combine(t,child)
    return {p=t.p+offset(t,child.p),a=t.a+child.a,
            s=vec(t.s.x*child.s.x,t.s.y*child.s.y,t.s.z*child.s.z)}
end
local function world(o,depth)
    if not o.parent then return o end
    assert((depth or 0)<32,"invalid parent chain")
    return combine(world(o.parent,(depth or 0)+1),o)
end
local objects,order,scripts,visuals,bodies,queue={},{},{},{},{},{}
local active,clear,elapsed=nil,vec(0),0
local function resolve(url)
    local id,part=(url or "."):match("^/?([^#]*)#?(.*)$")
    local o=(id=="" or id==".") and active.owner or objects[id]
    return assert(o,"unknown object "..tostring(url)),part
end
local function component(url)
    local o,id=resolve(url)
    return assert(o.parts[id],"unknown component "..url)
end
local function invoke(c,method,...)
    local fn=c.env[method]
    if not c.owner.deleted and c.enabled and fn then
        active=c
        return fn(c.self,...)
    end
end
local go,msg,label,sprite={},{},{},{}
function go.property(name,value) active.self[name]=value end
function go.get_id(id) return "/"..resolve(id).id end
function go.get_position(id) return vec(resolve(id).p) end
function go.get_world_position(id) return vec(world((resolve(id))).p) end
function go.set_position(v,id) resolve(id).p=vec(v) end
function go.set_scale(v,id) resolve(id).s=vec(v) end
function go.get_scale(id) return vec(resolve(id).s) end
function go.get(url,property)
    local o,id=resolve(url)
    if id~="" then return component(url).self[property] end
    if property=="position" then return vec(o.p) end
    return o.p[property:match("^position%.(.)$")]
end
function go.set(url,property,value)
    local o,id=resolve(url)
    if id~="" then component(url).self[property]=value
    elseif property=="position" then o.p=vec(value)
    else o.p[assert(property:match("^position%.([xyz])$"))]=value end
end
function go.delete(id) resolve(id).deleted=true end
function label.set_text(id,text) component(id).text=tostring(text) end
function label.get_text(id) return component(id).text end
function sprite.play_flipbook(id,name) component(id):play(name) end
local function send(o,part,name,data,from)
    assert(#queue<4096,"message queue limit")
    queue[#queue+1]={o,part,name,data,from}
end
function msg.post(url,name,data)
    if url=="@render:" and name=="clear_color" then clear=data.color return end
    local o,part=resolve(url)
    send(o,part,name,data or {},"/"..active.owner.id.."#"..active.id)
end
local function dispatch()
    local i=1
    while queue[i] do
        local o,part,name,data,from=table.unpack(queue[i])
        i=i+1
        if name=="set_parent" then
            local t=world(o)
            o.parent=data.parent_id and resolve(data.parent_id) or nil
            if data.keep_world_transform==1 or data.keep_world_transform==true then
                local base=o.parent and world(o.parent) or {p=vec(),s=vec(1),a=0}
                local delta=t.p-base.p
                local c,s=math.cos(base.a),math.sin(base.a)
                o.p=vec((c*delta.x+s*delta.y)/base.s.x,(c*delta.y-s*delta.x)/base.s.y,delta.z/base.s.z)
                o.s=vec(t.s.x/base.s.x,t.s.y/base.s.y,t.s.z/base.s.z)
                o.a=t.a-base.a
            end
            world(o)
        elseif name=="acquire_input_focus" or name=="release_input_focus" then
            o.focus=name=="acquire_input_focus"
        elseif name=="enable" or name=="disable" then
            for id,c in pairs(o.parts) do if part=="" or part==id then c.enabled=name=="enable" end end
        elseif name=="play_animation" then
            o.parts[part]:play(data.id)
        else
            for _,c in ipairs(o.scripts) do
                if part=="" or part==c.id then invoke(c,"on_message",name,data,from) end
            end
        end
    end
    queue={}
end
local api={
    msg=msg,go=go,label=label,sprite=sprite,hash=function(s)return s end,
    vmath={vector3=vec,vector4=vec,dot=dot,normalize=normalize,length=length},
    assert=assert,error=error,pairs=pairs,ipairs=ipairs,next=next,select=select,
    math=math,os={time=now},type=type,tonumber=tonumber,tostring=tostring,
    table=table,string=string,unpack=table.unpack,print=function()end
}
local function script(path)
    local env=setmetatable({},{__index=api})
    local fn,err=load(read_asset(path),"@"..path,"t",env)
    assert(fn,err)
    return env,fn()
end
local modules={}
function api.require(name)
    assert(name:match("^[%w_%.]+$") and not name:find("..",1,true),"invalid module")
    if not modules[name] then
        modules[name]=true
        local _,value=script(name:gsub("%.","/")..".lua")
        modules[name]=value or true
    end
    return modules[name]
end

local function make_sprite(c,data)
    local atlas=asset(one(data,"tile_set",one(one(data,"textures"),"texture")))
    local function image(node) return texture(one(node,"image")) end
    function c:play(name)
        self.frames,self.start,self.fps,self.mode={},elapsed,1,"PLAYBACK_NONE"
        for _,img in ipairs(atlas.images or {}) do
            if one(img,"image"):match("([^/]+)%.[^.]+$")==name then self.frames={image(img)} break end
        end
        for _,anim in ipairs(atlas.animations or {}) do
            if one(anim,"id")==name then
                self.frames={}
                for _,img in ipairs(anim.images or {}) do table.insert(self.frames,image(img)) end
                self.fps=one(anim,"fps",30)
                self.mode=one(anim,"playback","PLAYBACK_LOOP_FORWARD")
            end
        end
        assert(#self.frames>0,"unknown atlas animation "..name)
    end
    c:play(one(data,"default_animation",""))
    visuals[#visuals+1]=c
end

local function physics(c,data)
    local mode=one(data,"type")
    assert(mode=="COLLISION_OBJECT_TYPE_KINEMATIC" or mode=="COLLISION_OBJECT_TYPE_STATIC",
           "requires kinematic or static physics")
    local mask={}
    for _,g in ipairs(data.mask or {}) do mask[g]=true end
    local def=assert(one(data,"embedded_collision_shape"),"missing collision data")
    for _,shape in ipairs(def.shapes or {}) do
        local k=one(shape,"index",0)+1
        local ty=one(shape,"shape_type")
        assert(ty=="TYPE_SPHERE" or ty=="TYPE_BOX","unknown collision shape")
        bodies[#bodies+1]={c=c,group=one(data,"group"),mask=mask,t=transform(shape),
            fixed=mode=="COLLISION_OBJECT_TYPE_STATIC",circle=ty=="TYPE_SPHERE",
            x=assert(def.data[k]),y=ty=="TYPE_BOX" and assert(def.data[k+1]) or def.data[k]}
    end
end

local function make_part(o,node,kind,path)
    local c=transform(node)
    c.id,c.owner,c.enabled=one(node,"id"),o,true
    assert(not o.parts[c.id],"duplicate component")
    o.parts[c.id]=c
    if kind=="script" then
        active,c.self=c,{}
        c.env=script(path)
        table.insert(o.scripts,c)
        table.insert(scripts,c)
        return
    end
    local data=path and asset(path) or parse(one(node,"data"))
    if kind=="sprite" then
        make_sprite(c,data)
    elseif kind=="collisionobject" then
        physics(c,data)
    elseif kind=="label" then
        c.text=one(data,"text","")
        local font=asset(one(data,"font"))
        c.size=one(font,"size",16)
        select_font(one(font,"font"))
        c.color=xyz(one(data,"color"),1)
        c.width=one(one(data,"size"),"x",width)
        visuals[#visuals+1]=c
    else
        error("unsupported component "..kind)
    end
end
local function instance(node,proto)
    local o=transform(node)
    o.id,o.parts,o.scripts,o.children=one(node,"id"),{},{},node.children or {}
    assert(not objects[o.id],"duplicate instance")
    objects[o.id]=o
    order[#order+1]=o
    for _,part in ipairs(proto.components or {}) do
        local path=one(part,"component")
        make_part(o,part,path:match("%.([%w_]+)$"),path)
    end
    for _,part in ipairs(proto.embedded_components or {}) do make_part(o,part,one(part,"type")) end
    for _,override in ipairs(node.component_properties or {}) do
        local part=o.parts[one(override,"id")]
        for _,p in ipairs(override.properties or {}) do
            local v,ty=one(p,"value"),one(p,"type")
            if ty=="PROPERTY_TYPE_BOOLEAN" then v=v=="true"
            elseif ty=="PROPERTY_TYPE_NUMBER" then v=assert(tonumber(v))
            elseif ty=="PROPERTY_TYPE_VECTOR3" then
                local x,y,z=v:match("([^,]+),([^,]+),([^,]+)")
                v=vec(tonumber(x),tonumber(y),tonumber(z))
            elseif ty~="PROPERTY_TYPE_HASH" then error("unsupported property "..ty) end
            part.self[one(p,"id")]=v
        end
    end
end
for _,n in ipairs(scene.instances or {}) do instance(n,asset(one(n,"prototype"))) end
for _,n in ipairs(scene.embedded_instances or {}) do instance(n,parse(one(n,"data",""))) end
for _,o in ipairs(order) do
    for _,id in ipairs(o.children) do
        local child=assert(objects[id],"invalid child")
        assert(not child.parent,"multiple parents")
        child.parent=o
    end
end
assert(#scripts>0 and #visuals>0,"missing scripts or graphics")
for _,o in ipairs(order) do world(o) end
for _,c in ipairs(scripts) do invoke(c,"init") end
dispatch()

-- Collision shapes are in local units. Convert to world space only after script movement.
local abs,min,max,sqrt=math.abs,math.min,math.max,math.sqrt
local function sign(x) return x<0 and -1 or 1 end
local function contact(a,b)
    local dx,dy=a.p.x-b.p.x,a.p.y-b.p.y
    local px,py=a.w+b.w-abs(dx),a.h+b.h-abs(dy)
    if px<=0 or py<=0 then return end
    if a.circle and b.circle then
        local len=sqrt(dx*dx+dy*dy)
        if len>=a.w+b.w then return end
        if len>0 then return vec(dx/len,dy/len,0),a.w+b.w-len end
    elseif a.circle or b.circle then
        local box,r=b,a.w
        if b.circle then box,r=a,b.w end
        local x,y=dx-max(-box.w,min(dx,box.w)),dy-max(-box.h,min(dy,box.h))
        local len=sqrt(x*x+y*y)
        if len>=r then return end
        if len>0 then return vec(x/len,y/len,0),r-len end
    end
    if px<py then return vec(sign(dx),0,0),px end
    return vec(0,sign(dy),0),py
end
local function notify(a,b,n,d)
    local obj=a.c.owner
    if #obj.scripts==0 then return end
    local other="/"..b.c.owner.id
    local info={group=b.group,other_group=b.group,own_group=a.group,other_id=other,
                normal=n,distance=d,position=a.p,other_position=b.p}
    send(obj,"","contact_point_response",info,other)
    send(obj,"","collision_response",info,other)
end
local function collisions()
    local moving={}
    for _,b in ipairs(bodies) do
        b.live=b.c.enabled and not b.c.owner.deleted
        if b.live then
            local t=combine(combine(world(b.c.owner),b.c),b.t)
            local w,h=abs(t.s.x*b.x),abs(t.s.y*b.y)
            if b.circle then h=w
            else
                assert(abs(math.sin(t.a*2))<0.0001,"non-axis aligned box")
                if abs(math.sin(t.a))>0.5 then w,h=h,w end
            end
            b.w,b.h,b.p=w,h,t.p
            if not b.fixed then moving[#moving+1]=b end
        end
        b.visited=false
    end
    for _,a in ipairs(moving) do
        a.visited=true
        for _,b in ipairs(bodies) do
            if b.live and not b.visited and a.c.owner~=b.c.owner and a.mask[b.group] and b.mask[a.group] then
                local n,d=contact(a,b)
                if n then notify(a,b,n,d) notify(b,a,-n,d) end
            end
        end
    end
end

function input_event(key,down,changed,x,y)
    local id=bindings[key]
    if not id then return end
    local action={value=down and 1 or 0, pressed=changed and down, released=changed and not down,
                  repeated=down and changed, x=x, y=y, screen_x=x, screen_y=y}
    for i=#scripts,1,-1 do
        local c=scripts[i]
        if c.owner.focus and invoke(c,"on_input",id,action) then break end
    end
    dispatch()
end
function update_scene(dt)
    elapsed=elapsed+dt
    for _,c in ipairs(scripts) do invoke(c,"update",dt) end
    dispatch()
    collisions()
    dispatch()
    for _,c in ipairs(scripts) do invoke(c,"late_update",dt) end
    dispatch()
end
local function frame(c)
    local n=#c.frames
    if n==1 or c.mode=="PLAYBACK_NONE" then return c.frames[1] end
    local i=math.floor((elapsed-c.start)*c.fps)
    local ping=c.mode:find("PINGPONG")
    local period=ping and 2*n-2 or n
    if c.mode:find("LOOP") then i=i%period else i=min(i,ping and period or n-1) end
    if ping and i>=n then i=period-i end
    if c.mode:find("BACKWARD") then i=n-1-i end
    return c.frames[i+1]
end
function render_scene()
    background(clear.x,clear.y,clear.z)
    local list={}
    for i,c in ipairs(visuals) do
        if c.enabled and not c.owner.deleted then
            local t=combine(world(c.owner),c)
            t.c,t.index=c,i
            list[#list+1]=t
        end
    end
    table.sort(list,function(a,b)
        if a.p.z==b.p.z then return a.index<b.index end
        return a.p.z<b.p.z
    end)
    for _,t in ipairs(list) do
        local c=t.c
        if c.frames then
            paint(frame(c),t.p.x,t.p.y,t.s.x,t.s.y,t.a)
        else
            caption(c.text,t.p.x,t.p.y,c.size*t.s.y,c.width*t.s.x,c.color.x,c.color.y,c.color.z)
        end
    end
end
render_scene()
)lua"
