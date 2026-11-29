# VECTOR REIGN

「ベクトルの統治者」の意味を込めた作品名です。

DirectX 12 の自作エンジンで動く、3D 高速メカアクションです。
エンジン・エディター・ゲームを1つのリポジトリで開発しています。

- 描画・ECS・ジョブシステム・リソース管理・シーン・UI は自作。物理(Jolt)と一部の補助ライブラリは外部のものを使っています。
- メッシュシェーダー・レイトレーシング(DXR / RayQuery)・バインドレス描画・GPU パーティクルを使います。
- 描画の流れはレンダーグラフとしてデータで持ち、エディターのノードで組み替えられます。

> **このリポジトリはソースコードを読んでいただくためのものです。**
> 外部ライブラリとゲームの素材(モデル・テクスチャ・音・フォントなど)は、容量とライセンスの都合で含めていません。
> そのため、このリポジトリだけではビルド・起動はできません。

<!-- プレイ動画とスクリーンショットをここに置く
[![プレイ動画](https://img.youtube.com/vi/動画ID/maxresdefault.jpg)](https://www.youtube.com/watch?v=動画ID)
-->

## 見どころのコード

| 内容 | 場所 |
|---|---|
| ECS(アーキタイプ・チャンク・クエリ・依存の自動解決と並列実行) | [BaseProject/Source/Engine/ECS/](BaseProject/Source/Engine/ECS/) |
| ジョブシステム(ワークスティーリング・依存つきジョブ) | [BaseProject/Source/Engine/JobSystem/](BaseProject/Source/Engine/JobSystem/) |
| レンダーグラフ(パスの並べ替え・バリアの自動化・メモリエイリアシング) | [BaseProject/Source/Engine/Graphics/RenderingPipeline/RenderGraph/](BaseProject/Source/Engine/Graphics/RenderingPipeline/RenderGraph/) |
| レイトレーシング(DXR / RayQuery) | [BaseProject/Source/Engine/Graphics/Raytracing/](BaseProject/Source/Engine/Graphics/Raytracing/) |
| GPU パーティクル | [BaseProject/Source/Engine/Graphics/Particle/](BaseProject/Source/Engine/Graphics/Particle/) |
| シェーダー(メッシュシェーダー・GI・TAA ほか) | [BaseProject/Asset/Shader/](BaseProject/Asset/Shader/) |
| ゲームの ECS コンポーネントとシステム | [BaseProject/Source/Application/](BaseProject/Source/Application/) |
| エディター(ImGui) | [BaseProject/Source/Editor/](BaseProject/Source/Editor/) |

## 動作環境

| 項目 | 条件 |
|---|---|
| OS | Windows 11(64bit) |
| GPU | DirectX 12 Ultimate 対応(Shader Model 6.6・Resource Binding Tier 3・メッシュシェーダー Tier 1・レイトレーシング Tier 1.1) |
| CPU | AVX2 / FMA / F16C 対応 |
| 開発環境 | Visual Studio 2026(ツールセット v145)・C++20 |

## ビルド

1. `BaseProject/BaseProject.sln` を開き、構成を `Release`(または `Debug`)・`x64` にしてビルドします。
2. 作業ディレクトリは `BaseProject/` です(アセットのパスがここからの相対のため)。

外部ライブラリ(`Library/`)と、シェーダー・設定以外のアセット(`BaseProject/Asset/`)はこのリポジトリに含めていません。
ビルドと起動にはこの2つが必要です。

## フォルダ

```text
VECTOR_REIGN/
├─ README.md
├─ 資料/配布/                同梱するライセンスとクレジット
└─ BaseProject/
   ├─ BaseProject.sln        ソリューション(層ごとの5プロジェクト)
   ├─ BaseProject.props      全プロジェクト共通のビルド設定
   ├─ Source/
   │  ├─ Core/               どの層にも依存しない道具箱(数学・文字列・JSON など)
   │  ├─ Engine/             エンジン本体(描画・ECS・ジョブ・リソース・シーン・物理・音)
   │  ├─ Application/        ゲーム(ECS のコンポーネントとシステム・オブジェクト・UI)
   │  └─ Editor/             エディター(ImGui)
   └─ Asset/
      ├─ Shader/             HLSL
      └─ Data/               起動時に読む設定(エンジン・ゲーム・ユーザー)
```

層の依存は一方向です(上の層から下の層だけを参照します)。ビルドの設定(`BaseProject.props`)で上向きの Include を止めています。

```text
Core ← Engine ← Application ← Editor
```

### フォルダ名 Common / Core / Internal

| 名前 | 意味 |
|---|---|
| `Common` | プロジェクト全体で共通に使うもの |
| `Core` | そのディレクトリの中の共通 API。プロジェクト全体には公開しない |
| `Internal` | そのディレクトリの中でだけ使う。外のディレクトリからは参照しない |
