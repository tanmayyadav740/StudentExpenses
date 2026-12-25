const $ = (id) => document.getElementById(id);
let user = null, dashboard = null, expenses = [], authMode = "login";
const currency = (n) => new Intl.NumberFormat("en-IN", {style:"currency",currency:"INR",maximumFractionDigits:2}).format(Number(n||0));
const icons = {Food:"🍜",Travel:"🚌",Shopping:"🛍️",Education:"📚",Other:"✦"};
const colors = ["#8172ed","#69a5f5","#f2a36f","#56b997","#df83a6"];
async function api(path, options={}) {
  const res = await fetch(path, {credentials:"same-origin",headers:{"Content-Type":"application/json",...(options.headers||{})},...options});
  let data={}; try { data=await res.json(); } catch {}
  if(!res.ok) throw new Error(data.error || "Something went wrong.");
  return data;
}
function toast(message){const el=$("toast");el.textContent=message;el.classList.add("show");setTimeout(()=>el.classList.remove("show"),2600);}
function showAuth(){ $("authView").classList.remove("hidden"); $("appView").classList.add("hidden"); }
function showApp(){ $("authView").classList.add("hidden"); $("appView").classList.remove("hidden"); }
function setAuthMode(mode){
  authMode=mode; const register=mode==="register";
  $("authTitle").textContent=register?"Create your account":"Welcome back";
  $("authSubtitle").textContent=register?"Start building better money habits today.":"Sign in to see your student budget.";
  $("nameWrap").classList.toggle("hidden",!register);
  $("authName").required=register;
  $("authPassword").autocomplete=register?"new-password":"current-password";
  $("authSubmit").textContent=register?"Create account":"Sign in";
  $("switchText").textContent=register?"Already have an account?":"New to StudentSpend?";
  $("switchAuth").textContent=register?"Sign in":"Create account";
}
$("switchAuth").addEventListener("click",()=>setAuthMode(authMode==="login"?"register":"login"));
$("authForm").addEventListener("submit",async e=>{
  e.preventDefault(); const button=$("authSubmit"); button.disabled=true; button.textContent="Please wait…";
  try{
    const payload={email:$("authEmail").value.trim(),password:$("authPassword").value};
    const endpoint=authMode==="register"?"/api/register":"/api/login";
    if(authMode==="register")payload.username=$("authName").value.trim();
    const data=await api(endpoint,{method:"POST",body:JSON.stringify(payload)});
    user=data.user; await enterApp();
  }catch(err){toast(err.message);}
  finally{button.disabled=false;button.textContent=authMode==="register"?"Create account":"Sign in";}
});
async function enterApp(){
  showApp(); $("profileName").textContent=user.username; $("profileEmail").textContent=user.email;
  $("avatar").textContent=(user.username||"S").trim().charAt(0).toUpperCase();
  $("welcomeName").textContent=user.username.split(" ")[0];
  $("dateLabel").textContent=new Date().toLocaleDateString("en-IN",{weekday:"long",day:"numeric",month:"long"}).toUpperCase();
  await refresh();
}
async function refresh(){
  const [d,e]=await Promise.all([api("/api/dashboard"),api("/api/expenses")]);
  dashboard=d; expenses=e.expenses; render();
}
function render(){
  const d=dashboard, spent=d.total, budget=d.budget, pct=budget>0?Math.min(100,Math.max(0,d.percentage)):0;
  $("budgetValue").textContent=currency(budget); $("totalValue").textContent=currency(spent);
  $("remainingValue").textContent=currency(d.remaining); $("expenseCount").textContent=`${d.count} recorded expense${d.count===1?"":"s"}`;
  $("budgetHint").textContent=budget>0?"Your monthly spending limit":"Set a budget to get started";
  $("remainingHint").textContent=d.remaining<0?"Amount over budget":"Available to spend";
  $("statusTag").textContent=d.status; $("statusTag").className="soft-tag "+(d.remaining<0?"":"green-tag");
  $("usedPercent").textContent=`${Math.round(pct)}%`; $("usedAmount").textContent=`${currency(spent)} of ${currency(budget)}`;
  $("budgetProgress").style.width=`${pct}%`;
  $("budgetMessage").textContent=budget<=0?"Set your monthly budget to start tracking.":d.remaining<0?`You are ${currency(Math.abs(d.remaining))} over your budget. Review non-essential spending.`:pct>=80?"You have used at least 80% of your budget. Keep an eye on your remaining balance.":"Nice work — you are currently within your budget.";
  $("budgetProgress").style.background=d.remaining<0?"#e66d78":"linear-gradient(90deg,#7667ec,#a69bf9)";
  renderTransactions($("recentList"),expenses.slice(0,5),false); renderTransactions($("allList"),filteredExpenses(),true);
  renderCategories($("categoryList")); renderCategories($("insightCategories"));
  const sums={}; d.categories.forEach(x=>sums[x.category]=x.amount);
  const highest=Object.entries(sums).sort((a,b)=>b[1]-a[1])[0];
  $("highestCategory").textContent=highest?highest[0]:"—";
  $("averageExpense").textContent=currency(d.count?spent/d.count:0);
  $("insightStatus").textContent=budget>0?d.status:"Not set";
  $("suggestion").textContent=highest?`Your highest recorded spending is in ${highest[0]} (${currency(highest[1])}). Review purchases in this category and look for one small expense you can reduce next time.`:"Record a few expenses to receive a savings suggestion.";
}
function renderCategories(target){
  target.replaceChildren();
  const cats=["Food","Travel","Shopping","Education","Other"];
  const sums={}; (dashboard?.categories||[]).forEach(x=>sums[x.category]=x.amount);
  const max=Math.max(1,...Object.values(sums));
  let any=false;
  cats.forEach((cat,i)=>{
    const amount=sums[cat]||0; if(amount>0)any=true;
    const row=document.createElement("div");row.className="category-row";
    const name=document.createElement("span");name.className="category-name";name.textContent=cat;
    const track=document.createElement("div");track.className="category-track";
    const fill=document.createElement("div");fill.className="category-fill";fill.style.width=`${amount/max*100}%`;fill.style.background=colors[i];track.append(fill);
    const value=document.createElement("span");value.className="category-amount";value.textContent=currency(amount);
    row.append(name,track,value);target.append(row);
  });
  if(!any){const empty=document.createElement("div");empty.className="empty-small";empty.textContent="Add expenses to see your breakdown.";target.replaceChildren(empty);}
}
function filteredExpenses(){
  const q=($("searchInput")?.value||"").toLowerCase(),cat=$("categoryFilter")?.value||"";
  return expenses.filter(x=>x.description.toLowerCase().includes(q)&&(!cat||x.category===cat));
}
function renderTransactions(target,items,allowDelete){
  target.replaceChildren();
  if(!items.length){const empty=document.createElement("div");empty.className="empty-state";empty.textContent="No expenses recorded yet. Add your first expense to get started.";target.append(empty);return;}
  items.forEach(item=>{
    const row=document.createElement("div");row.className="transaction-row";
    const icon=document.createElement("div");icon.className=`category-icon ${item.category}`;icon.textContent=icons[item.category]||"✦";
    const copy=document.createElement("div");copy.className="transaction-copy";
    const title=document.createElement("strong");title.textContent=item.description;
    const meta=document.createElement("small");meta.textContent=`${item.category} · ${formatDate(item.created_at)}`;
    copy.append(title,meta);
    const amount=document.createElement("span");amount.className="transaction-amount";amount.textContent=`− ${currency(item.amount)}`;
    row.append(icon,copy,amount);
    if(allowDelete){const del=document.createElement("button");del.className="delete-btn";del.type="button";del.title="Delete expense";del.setAttribute("aria-label","Delete expense");del.textContent="×";del.addEventListener("click",()=>deleteExpense(item.id));row.append(del);}
    target.append(row);
  });
}
function formatDate(value){if(!value)return "Recently";const d=new Date(value.replace(" ","T")+"Z");return isNaN(d)?value:d.toLocaleDateString("en-IN",{day:"numeric",month:"short",year:"numeric"});}
async function deleteExpense(id){if(!confirm("Delete this expense?"))return;try{await api(`/api/expenses/${id}`,{method:"DELETE"});await refresh();toast("Expense deleted.");}catch(e){toast(e.message);}}
function openExpense(){ $("expenseForm").reset(); $("expenseDialog").showModal(); }
$("addTopBtn").addEventListener("click",openExpense);$("addTransactionBtn").addEventListener("click",openExpense);
$("expenseForm").addEventListener("submit",async e=>{
  e.preventDefault();
  try{await api("/api/expenses",{method:"POST",body:JSON.stringify({description:$("expenseDescription").value.trim(),category:$("expenseCategory").value,amount:Number($("expenseAmount").value)})});$("expenseDialog").close();await refresh();toast("Expense added successfully.");}
  catch(err){toast(err.message);}
});
$("editBudgetBtn").addEventListener("click",()=>{$("budgetInput").value=dashboard?.budget||"";$("budgetDialog").showModal();});
$("budgetForm").addEventListener("submit",async e=>{
  e.preventDefault();try{await api("/api/budget",{method:"PUT",body:JSON.stringify({budget:Number($("budgetInput").value)})});$("budgetDialog").close();await refresh();toast("Budget updated.");}catch(err){toast(err.message);}
});
document.querySelectorAll("[data-close]").forEach(b=>b.addEventListener("click",()=>$(b.dataset.close).close()));
$("viewAllBtn").addEventListener("click",()=>navigate("transactions"));
$("searchInput").addEventListener("input",()=>renderTransactions($("allList"),filteredExpenses(),true));
$("categoryFilter").addEventListener("change",()=>renderTransactions($("allList"),filteredExpenses(),true));
function navigate(page){
  ["overview","transactions","insights"].forEach(p=>{$(p+"Page").classList.toggle("hidden",p!==page);});
  document.querySelectorAll(".nav-link").forEach(b=>b.classList.toggle("active",b.dataset.page===page));
  $("pageTitle").textContent=page==="overview"?"Overview":page==="transactions"?"Transactions":"Spending insights";
}
document.querySelectorAll(".nav-link").forEach(b=>b.addEventListener("click",()=>navigate(b.dataset.page)));
$("logoutBtn").addEventListener("click",async()=>{try{await api("/api/logout",{method:"POST"});}catch{}user=null;showAuth();toast("You have signed out.");});
(async function boot(){try{const data=await api("/api/me");user=data.user;await enterApp();}catch{showAuth();}})();
