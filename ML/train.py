# 用法：python train.py cleaned.json [fixes.json] [--model=...] [--seed=N] [--no-goodexe] [--version=YY.MM.N] [--out-dir=DIR]
# 特征契约 27 维（必须与 HeuristicML.h 逐位对齐）：
#   raw 0-11 : owner toolwin topmost noact resizable minmax capsys notitle small large temp roaming
#   raw 12-16: hexclass young unsigned idle farcur   （缺失记 -1 哨兵；15/16 已解锁真实位）
#   派生 17-22: title_len ad_kw_hits known_good_exe widgetwin_class r_dlg32770 exe_digit_ratio
#   raw 17-20 追加为 23-26: parent_explorer parent_system parent_unknown same_proc_prev_fg
import json
import hashlib
import sys
from datetime import datetime
from pathlib import Path

import onnx

import numpy as np
from sklearn.ensemble import RandomForestClassifier, VotingClassifier
from sklearn.linear_model import LogisticRegression
from sklearn.preprocessing import StandardScaler
from sklearn.pipeline import Pipeline
from sklearn.model_selection import StratifiedKFold, GroupKFold, StratifiedGroupKFold, cross_val_predict
from sklearn.metrics import accuracy_score, roc_auc_score, average_precision_score
from skl2onnx import convert_sklearn
from skl2onnx.common.data_types import FloatTensorType
from sklearn.svm import SVC

try:
    from xgboost import XGBClassifier
except ImportError:
    XGBClassifier = None
try:
    from lightgbm import LGBMClassifier
except ImportError:
    LGBMClassifier = None

AD_KEYWORDS = [
    "广告", "优惠", "促销", "免费", "中奖", "礼包",
    "热点", "速看", "推荐", "清理", "加速", "升级", "弹窗", "资讯",
]
GOOD_EXES = {
    "devenv.exe", "code.exe", "chrome.exe", "msedge.exe", "firefox.exe",
    "windowsterminal.exe", "explorer.exe", "wechat.exe", "weixin.exe",
    "qq.exe", "dingtalk.exe", "tim.exe", "notepad.exe", "notepad++.exe",
    "everything.exe", "snipaste.exe", "listary.exe",
    # V2：本机常用工具 + 系统进程
    "steamwebhelper.exe", "steam.exe", "qbittorrent.exe", "rvrvpngui.exe",
    "mixline.exe", "mixline.ui.exe", "oopz.exe", "translucenttb.exe", "hyp.exe",
    "svchost.exe","cmd.exe","pwsh.exe","powershell.exe"
}

USE_GOOD_EXE = True

FEATURE_NAMES = [
    "r_owner", "r_toolwin", "r_topmost", "r_noact", "r_resizable", "r_minmax",
    "r_capsys", "r_notitle", "r_small", "r_large", "r_temp", "r_roaming",
    "r_hexclass", "r_young", "r_unsigned", "r_idle", "r_farcur",
    "title_len", "ad_kw_hits", "known_good_exe", "widgetwin_class",
    "r_dlg32770", "exe_digit_ratio",
    "parent_explorer", "parent_system", "parent_unknown", "same_proc_prev_fg",
]

def featurize(s: dict):
    raw = s.get("raw") or ""
    if len(raw) < 12:
        return None
    vec = []
    for i in range(12):
        c = raw[i]
        if c == 'T':   vec.append(1.0)
        elif c == 'F': vec.append(0.0)
        else:          return None
    for i in range(12, 17):
        c = raw[i] if i < len(raw) else 'U'
        v = 1.0 if c == 'T' else (0.0 if c == 'F' else -1.0)
        vec.append(v)

    title = (s.get("title") or "").lower()
    cls   = (s.get("class") or "").lower()
    exe   = (s.get("exe") or "").lower()

    t_len = s.get("title_len")
    kw = s.get("ad_kw_hits")
    if t_len is None: t_len = len(title)
    if kw is None:    kw = sum(1 for k in AD_KEYWORDS if k in title)

    vec.append(float(t_len))
    vec.append(float(kw))
    vec.append(1.0 if (USE_GOOD_EXE and exe in GOOD_EXES) else 0.0)
    vec.append(1.0 if "widgetwin" in cls else 0.0)
    vec.append(1.0 if cls == "#32770" else 0.0)
    vec.append(sum(1 for ch in exe if ch.isdigit()) / max(1, len(exe)))

    # 追加 4 维（对应 raw 17-20）：父进程类别 + 与刚在前台进程同进程；旧样本缺失记 -1 哨兵
    for i in range(17, 21):
        c = raw[i] if i < len(raw) else 'U'
        vec.append(1.0 if c == 'T' else (0.0 if c == 'F' else -1.0))
    return vec

def window_key(s):
    # raw 只取前 12 位：同窗口在不同 raw 版本时代的重复记录合并
    return (s.get("exe"), s.get("title"), s.get("class"),
            (s.get("raw") or "")[:12], s.get("score"))

def build_models(spw: float, seed: int):
    rf = lambda: RandomForestClassifier(
        n_estimators=200, class_weight="balanced",
        min_samples_leaf=2, random_state=seed)
    lr = lambda: Pipeline([("sc", StandardScaler()),
                           ("lr", LogisticRegression(max_iter=1000, C=0.1, class_weight="balanced"))])
    models = {
        "rf": rf(),
        "lr": lr(),
        "rf_lr": VotingClassifier([("rf", rf()), ("lr", lr())], voting="soft"),
    }

    models["svm"] = Pipeline([("sc", StandardScaler()),
                              ("svm", SVC(kernel="rbf", class_weight="balanced",
                                          random_state=seed))])

    if XGBClassifier is not None:
        models["xgb"] = XGBClassifier(
            n_estimators=100, max_depth=3, learning_rate=0.1,
            subsample=0.8, colsample_bytree=0.8, min_child_weight=3,
            scale_pos_weight=spw, random_state=seed, eval_metric="logloss")
    if LGBMClassifier is not None:
        models["lgb"] = LGBMClassifier(
            n_estimators=100, max_depth=3, learning_rate=0.1,
            subsample=0.8, colsample_bytree=0.8, min_child_samples=5,
            scale_pos_weight=spw, random_state=seed, verbose=-1)
    return models

def resolve_version(info_path: Path, rf_path: Path, override=None):
    # 版本号 YY.MM.N：同月自增，跨月从 1 开始；--version 可强制指定。
    if override:
        return override
    now = datetime.now()
    yymm = f"{now:%y}.{now:%m}"
    prev = None
    if info_path.exists():
        try:
            prev = json.loads(info_path.read_text(encoding="utf-8")).get("version")
        except Exception:
            prev = None
    if not prev and rf_path.exists():
        try:
            prev = {p.key: p.value for p in onnx.load(str(rf_path)).metadata_props}.get("version")
        except Exception:
            prev = None
    n = 1
    if isinstance(prev, str):
        parts = prev.split(".")
        if len(parts) == 3 and f"{parts[0]}.{parts[1]}" == yymm:
            try:
                n = max(1, int(parts[2]) + 1)
            except Exception:
                n = 1
    return f"{yymm}.{n}"


def main():
    global USE_GOOD_EXE
    chosen = "rf_lr"
    seed = 42
    version_override = None
    out_dir = Path(".")
    paths = []
    for a in sys.argv[1:]:
        if a.startswith("--model="):
            chosen = a.split("=", 1)[1]
        elif a.startswith("--seed="):
            seed = int(a.split("=", 1)[1])
        elif a.startswith("--version="):
            version_override = a.split("=", 1)[1]
        elif a.startswith("--out-dir="):
            out_dir = Path(a.split("=", 1)[1])
        elif a == "--no-goodexe":
            USE_GOOD_EXE = False
        else:
            paths.append(Path(a))
    if not paths:
        paths = sorted(p for p in Path(__file__).resolve().parent.glob("*.json")
                       if p.name not in ("cleaned.json", "conflicts.json"))
        print(f"自动载入 {len(paths)} 个 JSON: {', '.join(p.name for p in paths)}")
    if not USE_GOOD_EXE:
        print("消融模式：known_good_exe 已禁用")

    skipped = 0
    collected = []
    for src in paths:
        if not src.exists():
            continue
        try:
            data = json.loads(Path(src).read_text(encoding="utf-8"))
        except Exception as e:
            print(f"跳过 {src.name}: {e}")
            continue
        for s in data.get("samples", []):
            lab = s.get("label")
            if lab not in ("popup", "notpopup"):
                continue
            if not (s.get("exe") or "").strip():
                skipped += 1
                continue
            vec = featurize(s)
            if vec is None:
                skipped += 1
                continue
            collected.append((lab, s, vec))

    # 标签碰撞检测：同窗口特征不同标签 -> 整组跳过并报警
    labels_by_key = {}
    for lab, s, vec in collected:
        labels_by_key.setdefault(window_key(s), set()).add(lab)
    for k, v in labels_by_key.items():
        if len(v) > 1:
            print(f"标签碰撞，跳过: exe={k[0]} title={k[1]} raw={k[3]} labels={v}")

    seen = set()
    X, y, records = [], [], []
    for lab, s, vec in collected:
        k = window_key(s)
        if len(labels_by_key[k]) > 1 or k in seen:
            continue
        seen.add(k)
        X.append(vec)
        y.append(1 if lab == "popup" else 0)
        records.append(s)

    if skipped:
        print(f"跳过 {skipped} 条无效样本（空 exe / 缺 raw）")
    if len(X) < 30:
        print(f"有效样本太少（{len(X)}），先积累标注再训练。")
        return 1
    if len(set(y)) < 2:
        print("只有一类标签，无法训练二分类。")
        return 1

    X = np.asarray(X, dtype=np.float32)
    y = np.asarray(y, dtype=np.int64)
    uniq_idx, uniq_seen = [], set()
    for i in range(len(X)):
        k = tuple(float(t) for t in X[i])
        if k in uniq_seen: continue
        uniq_seen.add(k); uniq_idx.append(i)
    if len(uniq_idx) < len(X):
        print(f"去掉重复特征向量 {len(X) - len(uniq_idx)} 条")
        X, y, records = X[uniq_idx], y[uniq_idx], [records[i] for i in uniq_idx]
    print(f"有效样本: {len(X)}  弹窗: {int(y.sum())}  非弹窗: {int(len(y) - y.sum())}")

    # 特征/泄漏诊断（仅报告，不删除样本）
    col_var = X.var(axis=0)
    zero_cols = [FEATURE_NAMES[i] for i in range(X.shape[1]) if float(col_var[i]) == 0.0]
    print(f"零方差列({len(zero_cols)}): {', '.join(zero_cols) if zero_cols else '无'}")

    vec2labels, vec2idx = {}, {}
    for i, v in enumerate(X):
        k = tuple(float(t) for t in v)
        vec2labels.setdefault(k, set()).add(int(y[i]))
        vec2idx.setdefault(k, []).append(i)
    dup = sum(len(v) - 1 for v in vec2idx.values())
    conflicts = [k for k, labs in vec2labels.items() if len(labs) > 1]
    conflict_rows = sum(len(vec2idx[k]) for k in conflicts)
    print(f"重复特征向量: {dup} / {len(X)}（仅报告，不删除）")
    print(f"同特征不同标签(冲突): {len(conflicts)} 组 / {conflict_rows} 条（特征不足以区分的样本）")

    # 泄漏分组：同一窗口（exe/title/class）或特征完全相同（X 相同）的行并入同组，交给 GroupKFold，
    # 避免同一行/同特征样本同时落在 train 与 test；不删除任何样本。
    parent = list(range(len(X)))
    def _find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]; a = parent[a]
        return a
    def _union(a, b):
        ra, rb = _find(a), _find(b)
        if ra != rb: parent[ra] = rb
    by_win, by_vec = {}, {}
    for i, s in enumerate(records):
        wk = ((s.get("exe") or "").lower(), s.get("title") or "", (s.get("class") or "").lower())
        if wk in by_win: _union(i, by_win[wk])
        else: by_win[wk] = i
        vk = tuple(float(t) for t in X[i])
        if vk in by_vec: _union(i, by_vec[vk])
        else: by_vec[vk] = i
    groups = np.asarray([_find(i) for i in range(len(X))])
    n_groups = len(set(groups.tolist()))
    print(f"泄漏分组数: {n_groups} / {len(X)}")

    spw = float((y == 0).sum()) / max(1, int((y == 1).sum()))
    models = build_models(spw, seed)
    if chosen not in models:
        print(f"未知模型 {chosen}，可选: {list(models)}")
        return 1

    skf = StratifiedKFold(n_splits=5, shuffle=True, random_state=seed)
    gkf = GroupKFold(n_splits=min(5, n_groups)) if n_groups >= 2 else skf

    repeats = 5
    rows_acc = {k: [] for k in ("rf", "lr", "rf_lr")}
    for r in range(repeats):
        cv = StratifiedGroupKFold(n_splits=min(5, n_groups), shuffle=True, random_state=seed + r) if n_groups >= 2 else skf
        prob = {}
        for name in ("rf", "lr"):
            prob[name] = cross_val_predict(models[name], X, y, groups=groups if n_groups >= 2 else None,
                                           cv=cv, method="predict_proba")[:, 1]
        prob["rf_lr"] = prob["rf"] * prob["lr"]
        lab = {k: (prob[k] >= 0.5).astype(int) for k in ("rf", "lr")}
        lab["rf_lr"] = ((lab["rf"] == 1) & (lab["lr"] == 1)).astype(int)
        for name in ("rf", "lr", "rf_lr"):
            tp = int(((lab[name] == 1) & (y == 1)).sum())
            fp = int(((lab[name] == 1) & (y == 0)).sum())
            fn = int(((lab[name] == 0) & (y == 1)).sum())
            rows_acc[name].append({
                "acc": float(accuracy_score(y, lab[name])),
                "popup_precision": tp / (tp + fp) if tp + fp else 0.0,
                "popup_recall": tp / (tp + fn) if tp + fn else 0.0,
                "auc": float(roc_auc_score(y, prob[name])),
                "ap": float(average_precision_score(y, prob[name])),
            })
    print(f"== 分组5折×{repeats} 重复（mean±std，以此为准）==")
    repeat_metrics = {}
    repeat_summary = {}
    for name, rows in rows_acc.items():
        mean = {k: float(np.mean([x[k] for x in rows])) for k in rows[0]}
        std = {k: float(np.std([x[k] for x in rows])) for k in rows[0]}
        repeat_summary[name] = {k: round(v, 4) for k, v in mean.items()}
        print(f"  {name:<6} acc={mean['acc']:.3f}±{std['acc']:.3f}  P={mean['popup_precision']:.3f}  "
              f"R={mean['popup_recall']:.3f}  AUC={mean['auc']:.3f}±{std['auc']:.3f}  AP={mean['ap']:.3f}±{std['ap']:.3f}")
    repeat_metrics = repeat_summary

    def eval_models(cv, tag):
        print(f"== 模型对比（{tag}）==")
        out = {}
        for name, m in models.items():
            pre = cross_val_predict(m, X, y, groups=groups if isinstance(cv, GroupKFold) else None, cv=cv)
            out[name] = pre
            tp = int(((pre == 1) & (y == 1)).sum())
            fp = int(((pre == 1) & (y == 0)).sum())
            fn = int(((pre == 0) & (y == 1)).sum())
            p = tp / (tp + fp) if tp + fp else 0.0
            r = tp / (tp + fn) if tp + fn else 0.0
            print(f"  {name:<6} acc={accuracy_score(y, pre):.3f}  popup P={p:.3f} R={r:.3f}")
        return out

    eval_models(skf, "普通5折（行随机，偏乐观）")
    preds = eval_models(gkf, f"分组5折（{n_groups} 组，防泄漏；以此为准）")

    # 融合策略对比（裁决 C++ 侧 && 还是 ||），主指标用分组折
    rf_pre = np.asarray(preds["rf"])
    lr_pre = np.asarray(preds["lr"])
    print("== 融合策略对比（分组折外）==")
    for name, pre in [
        ("AND双票", ((rf_pre == 1) & (lr_pre == 1)).astype(int)),
        ("OR一票 ", ((rf_pre == 1) | (lr_pre == 1)).astype(int)),
    ]:
        tp = int(((pre == 1) & (y == 1)).sum())
        fp = int(((pre == 1) & (y == 0)).sum())
        fn = int(((pre == 0) & (y == 1)).sum())
        p = tp / (tp + fp) if tp + fp else 0.0
        r = tp / (tp + fn) if tp + fn else 0.0
        print(f"  {name} acc={accuracy_score(y, pre):.3f}  popup P={p:.3f} R={r:.3f}")

    # 准确率加权投票对比
    rf_prob = cross_val_predict(models["rf"], X, y, groups=groups, cv=gkf, method="predict_proba")[:, 1]
    lr_prob = cross_val_predict(models["lr"], X, y, groups=groups, cv=gkf, method="predict_proba")[:, 1]
    w_rf = accuracy_score(y, preds["rf"])
    w_lr = accuracy_score(y, preds["lr"])
    wsum = w_rf + w_lr
    print(f"== 准确率加权投票（w_rf={w_rf:.3f} w_lr={w_lr:.3f}，分组折外）==")
    fuse_wsoft = (w_rf * rf_prob + w_lr * lr_prob) / wsum
    hard_w = ((rf_pre == 1) * w_rf + (lr_pre == 1) * w_lr)
    for name, pre in [
        ("加权软投", (fuse_wsoft >= 0.5).astype(int)),
        ("加权硬投", (hard_w > wsum / 2).astype(int)),
    ]:
        tp = int(((pre == 1) & (y == 1)).sum())
        fp = int(((pre == 1) & (y == 0)).sum())
        fn = int(((pre == 0) & (y == 1)).sum())
        p = tp / (tp + fp) if tp + fp else 0.0
        r = tp / (tp + fn) if tp + fn else 0.0
        print(f"  {name} acc={accuracy_score(y, pre):.3f}  popup P={p:.3f} R={r:.3f}")

    pre = preds[chosen]
    print(f"== 误判明细（{chosen}，分组折外）==")
    n_bad = 0
    for s, yy, pp in zip(records, y, pre):
        if yy != pp:
            n_bad += 1
            print(f"  实际={'popup' if yy else 'notpopup'}"
                  f" 预测={'popup' if pp else 'notpopup'}"
                  f" | exe={s.get('exe')} title={s.get('title')} raw={s.get('raw')}")
    if n_bad == 0:
        print("  无")

    # === 全量训练并导出双模型（融合逻辑在 C++ 侧）===
    rf_final = RandomForestClassifier(
        n_estimators=200, class_weight="balanced",
        min_samples_leaf=2, random_state=seed)
    lr_final = Pipeline([("sc", StandardScaler()),
                         ("lr", LogisticRegression(max_iter=1000, C=0.1, class_weight="balanced"))])
    rf_final.fit(X, y)
    lr_final.fit(X, y)

    print("== RF 特征重要性（最终模型）==")
    for name, v in sorted(zip(FEATURE_NAMES, rf_final.feature_importances_),
                          key=lambda t: -t[1]):
        print(f"  {name:<15} : {v:.3f}")

    print("== LR 权重系数（正=弹窗倾向，负=非弹窗倾向）==")
    coef = lr_final.named_steps["lr"].coef_[0]
    for name, v in sorted(zip(FEATURE_NAMES, coef), key=lambda t: -abs(t[1])):
        print(f"  {name:<15} : {v:+.3f}")

    # === 导出双模型（版本号 + ONNX 元数据 + 同目录 popup_models.json）===
    out_dir.mkdir(parents=True, exist_ok=True)
    rf_path = out_dir / "popup_rf.onnx"
    lr_path = out_dir / "popup_lr.onnx"
    info_path = out_dir / "popup_models.json"

    version = resolve_version(info_path, rf_path, version_override)
    trained_at = datetime.now().isoformat(timespec="seconds")

    def group_metrics(pre):
        tp = int(((pre == 1) & (y == 1)).sum())
        fp = int(((pre == 1) & (y == 0)).sum())
        fn = int(((pre == 0) & (y == 1)).sum())
        p = tp / (tp + fp) if tp + fp else 0.0
        r = tp / (tp + fn) if tp + fn else 0.0
        return {"acc": round(float(accuracy_score(y, pre)), 4),
                "popup_precision": round(p, 4), "popup_recall": round(r, 4)}

    print(f"== 导出双模型（版本 {version}）==")
    init = [("input", FloatTensorType([None, X.shape[1]]))]
    meta = {
        "version": version,
        "trained_at": trained_at,
        "feature_count": str(int(X.shape[1])),
        "samples": str(int(len(X))),
        "seed": str(seed),
    }
    exported = {}
    sha = {}
    for kind, final, path in (("rf", rf_final, rf_path), ("lr", lr_final, lr_path)):
        try:
            onx = convert_sklearn(final, initial_types=init)
            for k, val in meta.items():
                entry = onx.metadata_props.add()
                entry.key = k
                entry.value = val
            data = onx.SerializeToString()
            path.write_bytes(data)
            sha[kind] = hashlib.sha256(data).hexdigest()
            exported[kind] = True
            print(f"已导出 {path.name}，特征数: {X.shape[1]}，版本 {version}")
        except Exception as e:
            exported[kind] = False
            print(f"{kind.upper()} 导出失败: {e}")

    info = {
        "version": version,
        "trained_at": trained_at,
        "feature_count": int(X.shape[1]),
        "feature_names": FEATURE_NAMES,
        "samples": int(len(X)),
        "popup": int(y.sum()),
        "notpopup": int(len(y) - y.sum()),
        "leak_groups": int(n_groups),
        "seed": int(seed),
        "models": {"rf": rf_path.name, "lr": lr_path.name},
        "sha256": sha,
        "cv": {"kind": "StratifiedGroupKFold", "folds": min(5, n_groups), "repeats": repeats},
        "metrics_group_cv": repeat_metrics,
        "exported": exported,
    }
    info_path.write_text(json.dumps(info, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"已写入 {info_path.name}（版本 {version}）")
    return 0

if __name__ == "__main__":
    sys.exit(main())