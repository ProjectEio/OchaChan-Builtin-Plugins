R"gml(
-- Parse the event source once. Each expression becomes a closure over its operands,
-- evaluated against the active instance at event time. Game text is never Lua code.
local current,other,locals,globals,first,globalvars
local functions,api={},{}
local function target(obj,key,write)
    if obj=="other" then return assert(other,"no collision instance") end
    if obj=="global" then return globalvars end
    if obj=="self" then return current end
    if obj then return assert(first[obj],"missing instance "..obj) end
    if locals[key]~=nil then return locals end
    if not write and globals[key]~=nil then return globals end
    return current
end
local function truth(v) return v==true or (type(v)=="number" and v>=0.5) end
local function number(v)
    if type(v)=="boolean" then return v and 1 or 0 end
    return assert(tonumber(v),"expected number")
end
local priority={["||"]=1,["&&"]=2,["=="]=3,["="]=3,["!="]=3,["<>"]=3,["<"]=4,
    ["<="]=4,[">"]=4,[">="]=4,["+"]=5,["-"]=5,["*"]=6,["/"]=6,["%"]=6}
local function binary(op,lhs,rhs)
    return function()
        local a=lhs()
        if op=="||" then return truth(a) or truth(rhs()) end
        if op=="&&" then return truth(a) and truth(rhs()) end
        local b=rhs()
        if op=="=" or op=="==" then return a==b end
        if op=="!=" or op=="<>" then return a~=b end
        if op=="<" then return a<b end
        if op==">" then return a>b end
        if op=="<=" then return a<=b end
        if op==">=" then return a>=b end
        if op=="+" and type(a)=="string" and type(b)=="string" then
            assert(#a+#b<16384,"GML string limit")
            return a..b
        end
        a,b=number(a),number(b)
        if op=="+" then return a+b end
        if op=="-" then return a-b end
        if op=="*" then return a*b end
        if op=="/" then return a/b end
        return math.fmod(a,b)
    end
end
local function compile(src,path)
    local pos,tok,quoted=1
    local function fail(msg) error(path.." @"..pos.." "..msg) end
    local function advance()
        quoted=false
        while true do
            pos=src:match("^%s*()",pos)
            local pair=src:sub(pos,pos+1)
            if pair=="//" then pos=src:find("\n",pos,true) or #src+1
            elseif pair=="/*" then pos=(src:find("*/",pos+2,true) or fail("unfinished comment"))+2
            else break end
        end
        local ch=src:sub(pos,pos)
        local pair=src:sub(pos,pos+1)
        if ch=='"' or ch=="'" then
            local i=pos+1
            while i<=#src and src:sub(i,i)~=ch do
                if src:sub(i,i)=="\\" then i=i+1 end
                i=i+1
            end
            if i>#src then fail("unfinished string") end
            quoted,tok,pos=true,src:sub(pos+1,i-1):gsub("\\(.)",{n="\n",t="\t",['"']='"',["\\"]="\\"}),i+1
        elseif #pair==2 and (priority[pair] or pair:match("^[%+%-%*/]=$") or pair=="++" or pair=="--") then
            tok,pos=pair,pos+2
        else
            tok=src:match("^[%a_][%w_]*",pos) or src:match("^%d+%.?%d*",pos) or ch
            pos=pos+#tok
        end
    end
    local function eat(s) if not quoted and tok==s then advance() return true end end
    local function need(s) if not eat(s) then fail("expected "..s.." found "..tok) end end
    local function name()
        if quoted or not tok:match("^[%a_]") then fail("identifier expected") end
        local k=tok
        advance()
        return k
    end
    local expr,statement
    local function call(fn)
        local args={}
        if not eat(")") then
            repeat args[#args+1]=expr(1) until not eat(",")
            need(")")
        end
        return function()
            local values={}
            for i,v in ipairs(args) do values[i]=v() end
            local f=functions[fn] or api[fn]
            if not f then fail("unimplemented function "..fn) end
            return f(table.unpack(values))
        end
    end
    local function variable(key)
        if eat(".") then return key,name() end
        return nil,key
    end
    local function atom()
        if eat("(") then local a=expr(1) need(")") return a end
        if eat("!") then local a=atom() return function() return not truth(a()) end end
        if eat("-") then local a=atom() return function() return -number(a()) end end
        if quoted or tonumber(tok) then
            local v=quoted and tok or tonumber(tok)
            advance()
            return function() return v end
        end
        local k=name()
        if eat("(") then return call(k) end
        local obj,key=variable(k)
        return function()
            local value=target(obj,key,false)[key]
            if value==nil then fail("uninitialized variable "..key) end
            return value
        end
    end
    function expr(level)
        local left=atom()
        while not quoted and (priority[tok] or 0)>=level do
            local op=tok
            advance()
            left=binary(op,left,expr(priority[op]+1))
        end
        return left
    end
    local function block()
        local statements={}
        while tok~="" and tok~="}" do
            local f=statement()
            statements[#statements+1]=f
        end
        return function() for _,fn in ipairs(statements) do fn() end end
    end
    local function noop() end
    function statement()
        if eat(";") then return noop end
        if eat("{") then local run=block() need("}") return run end
        if eat("if") then
            local test=expr(1)
            local yes=statement()
            local no=eat("else") and statement() or noop
            return function() if truth(test()) then yes() else no() end end
        end
        if eat("function") then
            local k=name()
            need("(")
            local params={}
            if not eat(")") then repeat params[#params+1]=name() until not eat(",") need(")") end
            need("{")
            local body=block()
            need("}")
            functions[k]=function(...)
                local prev=locals
                locals={}
                for i,p in ipairs(params) do locals[p]=select(i,...) end
                body()
                locals=prev
            end
            return noop
        end
        local localvar=eat("var")
        local id=name()
        if eat("(") then local doCall=call(id) eat(";") return doCall end
        local obj,key=variable(id)
        local op=tok
        local value
        if eat("++") or eat("--") then value=function() return 1 end
        elseif eat("=") or eat("+=") or eat("-=") or eat("*=") or eat("/=") then value=expr(1)
        elseif localvar then op="=" value=function() return 0 end
        else fail("unsupported assignment "..op) end
        eat(";")
        if op~="=" then
            value=binary(op:sub(1,1),function() return target(obj,key,false)[key] end,value)
        end
        return function()
            local scope=localvar and locals or target(obj,key,true)
            scope[key]=value()
        end
    end
    advance()
    local run=block()
    if pos<=#src then fail("unexpected token") end
    return run
end
)gml"
